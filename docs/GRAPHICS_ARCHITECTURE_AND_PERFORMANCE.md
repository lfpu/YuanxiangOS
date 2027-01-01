# YuanxiangOS 图形架构与 GUI 性能优化报告

- 日期：2026-12-18
- 平台：32-bit x86，GRUB Multiboot，freestanding C++
- 验收环境：Windows QEMU + WSL Ubuntu 构建环境
- 生产镜像：`build/yuanxiangos.iso`，约 5.6 MiB
- 本阶段状态：字体更新、软件渲染优化、VirtIO GPU 2D 显示后端和相关测试已完成。

## 1. 字体系统

原有 8x8 VGA 位图字体存在锯齿明显、字符形状生硬、现代 GUI 风格不一致等问题。

本阶段引入 DejaVu Sans 13px 和 DejaVu Sans Mono 11px 的离线灰度字形图集。GUI 标题和标签采用比例字体，终端及兼容 SDK 文本保留等宽布局或固定字符步进，避免破坏已有应用 ABI 和控件布局。使用灰度覆盖率进行 Alpha 混合，不需要在内核中引入 FreeType 或运行时字体解析器。

相关资源：

- `kernel/graphics/fonts/ui_font_atlas.h`：预生成字形图集。
- `kernel/graphics/fonts/DEJAVU_LICENSE.txt`：字体许可证。
- `kernel/vga.cpp`：字形绘制、像素混合和文本宽度计算。
- `kernel/gui.cpp`：GUI 标签和窗口标题布局。

旧 VGA 字体仍保留用于兼容路径。本阶段未引入完整 Unicode 排版、动态字号及字体文件加载系统。

## 2. 图形架构

当前数据流：

1. 内核应用和 Ring 3 应用通过原有 GUI/SDK 接口提交绘制内容。
2. Window Manager 管理窗口位置、焦点、遮挡和损伤区域。
3. GUI compositor 根据损伤区域合成桌面、窗口、Dock 和鼠标。
4. VGA 渲染层维护 RGB 软件后备缓冲区。
5. GraphicsBackend 选择软件 framebuffer 或 VirtIO GPU 2D 显示后端。
6. 软件后端向启动 framebuffer 写入变更像素；VirtIO 后端将变更区域复制到 DMA backing resource，并提交 transfer 和 flush 命令。

关键文件：

- `kernel/gui.cpp`
- `kernel/vga.cpp`、`kernel/vga.h`
- `kernel/graphics/graphics_backend.h`、`graphics_backend.cpp`
- `kernel/graphics/pci.cpp`、`pci.h`
- `kernel/graphics/virtio_pci.cpp`、`virtio_pci.h`
- `kernel/graphics/virtio_gpu.cpp`、`virtio_gpu.h`
- `kernel/graphics/virtio_gpu_protocol.h`
- `kernel/graphics/corner_cache.h`
- `kernel/graphics/window_cache.h`

## 3. CPU 软件渲染优化

### 3.1 局部合成和脏矩形

窗口移动时合并新旧窗口位置、阴影和鼠标相关损伤区域。合成器只更新指定区域并跳过不相交窗口。焦点、窗口生命周期等未知变化继续使用保守的完整重绘路径。

### 3.2 独立鼠标更新

鼠标使用 save-under 软件光标机制。普通桌面移动不触发完整场景合成，只恢复旧光标区域并绘制新光标区域。8x16 光标在正常移动时对应两块共256像素的呈现区域，32bpp 下为1024字节的逻辑呈现量。

### 3.3 像素缓存

- 桌面壁纸生成后放入可选物理内存缓存，局部重绘通过连续像素复制恢复背景。
- 窗口拖动期间使用可复用的客户区 RGB 缓存，最大4 MiB。
- 内容变化、焦点变化和键盘输入触发缓存失效，拖动结束释放缓存页。
- 圆角覆盖率预计算并缓存，减少重复子像素计算。
- Dock 和顶部状态栏通过损伤区域判断避免无关重绘；未实现独立 Dock 像素缓存。

### 3.4 批量像素操作

使用 x86 REP MOVSL 和 REP STOSL 实现连续32位像素复制与填充。Alpha 混合采用整数并行红蓝通道计算和精确的舍入除255公式。

最后一轮优化将圆角矩形拆分为连续内部行和边角覆盖率区域，将裁剪、前景乘法及圆角判断移出像素混合热点循环。同时减少不透明窗口下不可见阴影的重复混合。这是本阶段窗口拖动性能提升的关键优化。

### 3.5 SSE2 策略

当前 SDK 为 integer-only Ring 3 ABI，尚无完整 x87/MMX/SSE 上下文保存机制。内核继续使用 `-msoft-float -mno-sse -mno-sse2 -mno-mmx`，不为 GUI 性能而破坏进程隔离。实际测试表明，现有整数批处理已达到本阶段实用性能目标。SSE2 留待未来实现完整 CPU 扩展状态管理后评估。

## 4. GPU 支持范围

| 设备或后端 | 当前支持 | 验证状态 |
|---|---|---|
| QEMU Standard VGA | 软件 framebuffer | 1920x1080 鼠标、窗口拖动和双应用通过 |
| QEMU VirtIO VGA | Modern VirtIO PCI GPU 2D resource、DMA、scanout、transfer、flush | 实际激活，鼠标、窗口拖动及双应用通过 |
| QEMU VMware SVGA | PCI 检测及软件 framebuffer 回退 | 1920x1080 鼠标和窗口拖动通过 |
| VirtualBox VMSVGA | 原生硬件加速驱动未实现 | 实际 VirtualBox 尚未验收 |
| Intel、AMD、NVIDIA 物理 GPU | 无原生驱动 | 未验证 |

VirtIO GPU 2D 后端实现的是虚拟显卡资源传输和显示呈现，不是 GPU 着色器合成。当前图形合成、字体、圆角和阴影仍由 CPU 完成。不能据此宣称已支持通用物理 GPU 加速或 3D 渲染。

不支持的设备及初始化失败情况使用启动 framebuffer 软件路径。驱动存在运行时失败后的软件回退逻辑，但运行中设备重置、传输故障注入、完整显示恢复尚未进行专项测试。

## 5. 实际性能测试

### 5.1 测试方法

使用 `test_window_drag.py` 启动 QEMU，在 1920x1080 下发送180次连续鼠标移动输入，并对 Counter 应用进行连续标题栏拖动。通过 QMP 截图差异和串口 GUI-PERF 统计验证窗口确实移动，而非单纯光标移动。

### 5.2 连续窗口拖动前后对比

| 后端 | 最后一轮优化前稳定窗口拖动更新率 | 最后一轮优化后稳定更新率 | 优化前平均耗时 | 优化后平均耗时 |
|---|---:|---:|---:|---:|
| Standard VGA 软件 | 35-38 FPS | 63-66 FPS | 25-26ms | 1ms |
| VirtIO GPU 2D | 32-33 FPS | 50-55 FPS | 28-30ms | 6-7ms |
| VMware SVGA 软件回退 | 36-38 FPS | 62-64 FPS | 26-27ms | 1ms |

数据来自连续拖动期间的代表性稳定统计窗口，不包括应用启动、鼠标按下或释放等过渡采样。PIT 为100Hz，耗时通过10ms粒度的系统 tick 累计后计算平均值，因此1ms是统计平均数，不代表具备1ms精度的逐帧测量。

最后一轮优化前后，软件后端代表性平均耗时下降约96%，VirtIO 后端下降约75%-80%。这些是同一 QEMU 测试环境中的结果，不构成所有硬件和任意应用场景的性能保证。

### 5.3 独立鼠标更新

| 后端 | 最终连续移动期间代表性更新率 |
|---|---:|
| Standard VGA 软件 | 63-64次/秒 |
| VirtIO GPU 2D | 61-65次/秒 |
| VMware SVGA 软件回退 | 63次/秒 |

独立鼠标更新期间没有完整或局部场景合成帧。GUI-PERF 的 compose_ms 为0仅表示该类事件不计入场景合成耗时，并非实际显示延迟为0。

GUI-PERF 的 FPS 是内核处理的更新次数，不是宿主显示器物理刷新率。pixels、bytes 为逻辑呈现区域统计，不是 PCI 总线实际流量。

### 5.4 VirtIO 性能说明

当前 VirtIO 每次呈现需要复制变更区域并同步提交 transfer-to-host 和 resource-flush 命令，因此在当前 QEMU 环境中未表现出比直接 framebuffer 更高的窗口拖动速度。后续可通过命令批处理、异步队列及资源管理降低同步开销。不能为了追求 GPU 名义加速而忽略软件后端的实际性能优势。

## 6. 最终回归结果

| 项目 | 结果 |
|---|---|
| WSL make iso | PASS |
| grub-file --is-x86-multiboot build/kernel.bin | PASS |
| ISO 内四个应用打包校验 | PASS |
| 软件后端双 Ring 3 GUI 应用 | PASS |
| VirtIO 后端双 Ring 3 GUI 应用 | PASS |
| Standard VGA 连续鼠标及窗口拖动 | PASS |
| VirtIO 连续鼠标及窗口拖动 | PASS |
| VMware SVGA 软件回退连续鼠标及窗口拖动 | PASS |
| 640x480 SDK GUI 生命周期及像素断言 | PASS |
| 1024x768 SDK GUI 生命周期及像素断言 | PASS |
| 1280x720 SDK GUI 生命周期及像素断言 | PASS |
| 1920x1080 SDK GUI 生命周期及像素断言 | PASS |
| 独立 ColorDemo SDK 应用更新 | PASS |
| 应用状态隔离与资源回收 | PASS |

生产内核 SHA256：`8a445701db5464e4094db2c97929303bcd2b9fc26a86bff6abab00dd4a9bb4c8`

生产 ISO SHA256：`64ad2eae1e0de1c1fd47684691bab1e9c07182ba42ae5d0562502ea46f22ef93`

独立应用更新验收确认生产内核、生产 ISO 和原始应用文件保持不变。

## 7. 构建、启动与复现

在 WSL Ubuntu 项目根目录执行：

```bash
make iso
grub-file --is-x86-multiboot build/kernel.bin
```

普通软件 framebuffer：

```bash
qemu-system-i386 -m 128 -cdrom build/yuanxiangos.iso -vga std
```

VirtIO GPU 2D：

```bash
qemu-system-i386 -m 128 -cdrom build/yuanxiangos.iso -vga none -device virtio-vga,disable-legacy=on
```

VMware 兼容显示设备：

```bash
qemu-system-i386 -m 128 -cdrom build/yuanxiangos.iso -vga vmware
```

Windows 项目根目录测试命令：

```powershell
python test_graphics_backend.py --backend std
python test_graphics_backend.py --backend virtio
python test_graphics_backend.py --backend vmware
python test_window_drag.py --backend std
python test_window_drag.py --backend virtio
python test_window_drag.py --backend vmware
python test_multi_app_qemu.py
python test_multi_app_virtio.py
python test_sdk_acceptance.py
```

SDK acceptance 脚本当前没有 --help 参数，直接运行即可。最终完整测试耗时约278秒，建议预留至少300秒以上的执行时间。

截图、QEMU 日志及串口性能日志位于 `build/graphics-backend-test/`、`build/window-drag-test/`、`build/multi-app-test/`、`build/multi-app-virtio-test/` 和 `build/sdk-acceptance/`。

## 8. 后续图形系统路线

以下不属于本阶段已实现能力：

1. VirtIO 命令队列批处理和异步呈现，减少同步等待。
2. VirtIO cursor queue 与真正独立的设备光标。
3. 原生 VMware SVGA/VMSVGA FIFO 2D 加速驱动及真实 VirtualBox 验收。
4. 窗口独立 backing surface 与常驻缓存，进一步提升多窗口持续交互性能。
5. GPU 着色器或 VirGL 等 GPU 合成路径。
6. 完整 x87/SIMD 上下文管理及可选 SSE2 渲染。
7. GPU 运行时故障注入及完整显示恢复测试。
8. DPI 缩放、动态字体尺寸及完整 Unicode 文本系统。

## 9. 结论

本阶段完成了 YuanxiangOS 从基础软件 GUI 向可切换显示后端、局部合成、字形抗锯齿和像素批处理的图形架构升级。1920x1080 下软件渲染已经达到约60次每秒的代表性连续窗口拖动更新率，VirtIO GPU 2D 也具备正常可用的显示呈现和应用交互能力。所有最终执行的多分辨率及 Ring 3 应用回归通过。后续 GPU 合成能力应在保留当前软件渲染兼容性和性能基线的基础上继续开发。

## 10. VirtualBox 实际运行专项优化（第二阶段）

### 10.1 问题复现与环境差异

用户在实际 VirtualBox 中反馈快速窗口拖动存在画面切断，快速鼠标移动不够流畅。此前 QEMU 内部更新率和拖动终点截图不足以证明真实显示体验。

实际环境：VirtualBox 7.2.8r173730、VBoxVGA、32MB RAM、128MB VRAM、单核、PS/2 鼠标、1920x1080x32bpp、3D 加速关闭。宿主采用 Hyper-V NEM 执行模式，日志报告 Snail execution mode。VBoxVGA 调试接口报告显示刷新间隔20ms，约50Hz刷新周期。

建立独立测试机 YuanxiangOS-VBox-Performance，以真实 VirtualBox COM 接口进行输入注入和截图采集。原 test 虚拟机及其虚拟硬盘配置保持不变，未修改 Windows、Hyper-V 或 WSL2 配置。

### 10.2 图形显示修复

新增 `kernel/graphics/vbe_flip.h` 和 `kernel/graphics/vbe_flip.cpp`，实现 VBoxVGA 双显存页面呈现：

1. 检测 PCI 80EE:BEEF 设备及实际 framebuffer 地址。
2. 检查 DISPI ID、分辨率、32位RGB格式、扫描线长度、虚拟宽高以及双页面映射范围。
3. 适配 VBoxVGA 0xB0C4 与 Bochs 扩展寄存器语义差异。
4. 在隐藏显存页面更新完整场景后，通过 YOffset 寄存器切换显示页面。
5. 维护前一帧与当前帧损伤区域，仅补齐必要区域，避免重叠区域重复复制。
6. 独立光标旧位置和新位置合并为一次页面提交。
7. 在内存充足时启用双页面 RAM 镜像，对16像素块进行精确比较，只写入实际变化的连续区间。
8. 内存不足时自动保留普通双页面复制路径。

实际设备报告 virtual_height=17476，PCI BAR为0xE0000000至0xE7FFFFFF，128MiB显存。测试已确认 vbe-pageflip 后端实际激活。

RAM 镜像在1920x1080下占用16588800字节，约15.82MiB。32MB RAM环境下自动禁用；128MB环境下实际启用。低内存壁纸重新生成路径也已限制在当前损伤区域内。

页面翻转用于减少直接写入可见显存所导致的画面不完整风险，但当前没有经过垂直消隐同步验证，不能承诺所有物理显示帧绝对无撕裂。

### 10.3 提高鼠标响应速度

- PS/2 采样率请求提升至200Hz，并检查设备 ACK。
- VirtualBox debugvm info ps2m 实际确认200 reports/sec。
- 修正位移溢出时两个轴全部丢弃的问题。
- 完整鼠标数据包到达后允许抢占正在运行的 Ring 3 进程，尽快返回 GUI 主循环。
- GUI阶段调度时间片从50ms缩短至约10ms；启动自检仍使用原5 tick时间片。
- 保留100Hz PIT及原有SDK计时接口。
- 增加鼠标包、溢出次数、CPU合成耗时、显存呈现耗时及实际显存写入像素数统计。

独立按钮事件队列仍未实现，鼠标和键盘事件的真实端到端显示延迟尚未测量。

### 10.4 实际性能对照

以下是1920x1080、真实VirtualBox、120Hz或200Hz输入注入测试中代表性稳定时段的内部GUI更新率，不是宿主显示器物理帧率。

| 测试版本 | RAM | 输入频率 | 窗口水平拖动更新率 | 平均呈现/处理耗时 |
|---|---:|---:|---:|---:|
| 直接可见显存基线 | 32MB | 120Hz | 58-74/s | 11-15ms（整体处理） |
| 初始双页面翻转 | 32MB | 120Hz | 30-33/s | 29-32ms（整体处理） |
| 优化双页面翻转 | 32MB | 120Hz | 67-69/s | 14ms |
| RAM镜像差分复制 | 128MB | 120Hz | 102-110/s | 4-6ms |
| 最终RAM镜像版本 | 128MB | 200Hz | 84-115/s | 5-8ms |

最终128MB版本在200Hz输入测试下，独立鼠标内部更新达到184-187次/秒，测试期间鼠标溢出统计为0。

连续二维拖动与同时采集截图时，最终32MB版本代表性内部更新率为40-45/s，平均呈现20-23ms；最终128MB版本代表性内部更新率为85-101/s，平均呈现5-8ms。两组输入频率不同，不应视为严格控制变量的A/B对照。

CPU合成在多数稳定采样区间内低于10ms系统计时粒度，显存呈现是主要剩余瓶颈。MOVNTI实验没有提供稳定收益，已移除。未修改PAT、MTRR或宿主缓存设置。

### 10.5 连续画面完整性测试

| 指标 | 最终32MB版本 | 最终128MB版本 |
|---|---:|---:|
| 输入频率 | 120Hz | 200Hz |
| 连续二维拖动时长 | 约5秒 | 约5秒 |
| 实际截图数量 | 158 | 184 |
| 截图采样率 | 31.60/s | 36.78/s |
| 连续重复位置 | 19 | 1 |
| 不同窗口位置数量 | 55 | 85 |
| 截图间隔P50 | 28.79ms | 26.61ms |
| 截图间隔P95 | 45.08ms | 31.93ms |
| 最大截图间隔 | 66.25ms | 35.07ms |
| 检测到窗口行错位 | 0 | 0 |

两组测试的窗口行对齐断言均通过。截图采集速度低于虚拟显示设备刷新频率，因此不能排除采样间隔内发生的短暂撕裂，也不能以截图采样率代替真实屏幕帧率。

### 10.6 最终兼容性回归

- QEMU软件后端双Ring 3应用：PASS。
- QEMU VirtIO GPU 2D双Ring 3应用：PASS。
- 640x480、1024x768、1280x720、1920x1080 SDK GUI生命周期及像素断言：全部PASS。
- 独立SDK应用更新、生产内核和生产ISO保持不变：PASS。
- 真实VirtualBox启动、PCI检测、VBE页面翻转、PS/2输入及连续窗口画面采样：PASS。

最终已验收生产ISO SHA256：d6c22022794b41a4cd12d9a2a367d8a195490129e91321a94461453cd38d5125

最终已验收内核 SHA256：3c85b73a154630fadf739dc2c76bb826e5a3427ce39bbc051e4692266627d637

### 10.7 推荐 VirtualBox 配置

建议将YuanxiangOS虚拟机系统内存从32MB提高至128MB，显存保持128MB，显卡控制器保持VBoxVGA，以启用当前已实际验证的RAM镜像差分呈现。无需开启3D加速，也无需关闭Hyper-V或影响WSL2。

如果必须使用32MB RAM，系统仍支持双页面呈现，但快速拖动时可能受显存传输耗时及宿主虚拟化性能限制。目前尚未实现低内存压缩镜像、VMMDev独立设备光标、原生VMSVGA FIFO加速和设备刷新同步。这些是后续继续改善低内存显示流畅度的方向。

真实VirtualBox自动化测试脚本：`tools/test_vbox_motion.py`、`tools/test_vbox_continuous_frames.py`。实验日志和连续截图统计保存在 `build/vbox-motion/`。

本阶段已完成实际VirtualBox专项实现及自动化验收，但用户在原test虚拟机中的最终主观流畅度仍需使用最新ISO重新体验。
