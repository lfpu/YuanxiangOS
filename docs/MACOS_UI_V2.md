# YuanxiangOS Pacific UI

## 设计方向

彻底替换 Aurora 的 Windows 式桌面结构，参考现代 macOS 的布局、视觉层次与交互方式，但使用 YuanxiangOS 自有品牌和原创图标。

## 当前问题

- 默认启动请求为640×480×8，内部绘制上限1024×768。
- 8-bit索引色不能自然表达连续色彩及透明合成。
- 桌面背景是硬边界水平色带，而非连续渐变。
- 8×8位图字体、简单几何图标和实色阴影导致明显的低分辨率及塑料质感。

## 新版桌面

- 默认使用连续的深海蓝、紫罗兰、淡青色抽象曲面壁纸，禁止大块水平纯色色带。
- 顶部全宽菜单栏，高28px，半透明浅色材质，左侧YuanxiangOS原创标志及应用名称，右侧显示实际分辨率与系统状态。
- 移除原有Windows式Start按钮和全宽底部任务栏。
- 底部居中悬浮Dock，高80px，距屏幕底部12px，圆角22px，图标48至56px，间距12px。
- Dock永久保留Files、Terminal和About入口，运行中的应用下方显示小圆点，点击恢复、启动或切换窗口。
- 桌面保持简洁，不再默认排列四个粗糙快捷图标。

## 窗口

- 左上角红黄绿圆形控制按钮，分别对应关闭、最小化及最大化/恢复。
- 控制按钮直径12px，命中区域20px，中心间距20px。
- 标题栏高44px，窗口圆角12px，使用柔和多层透明阴影。
- 窗口背景#FFFFFF，工具栏#F5F5F7，侧栏#F0F1F4，主文字#252529，次文字#86868B，强调色#007AFF。
- Files采用Finder式侧栏、导航工具栏、浅色文件列表及只读文件预览。
- Terminal使用深色内容区域#191B20，保留现有输入、Clear和Enter行为。
- 所有绘制和命中区域共享布局函数，最大化窗口不能覆盖菜单栏及Dock。

## 品牌与启动

原创标志采用三个圆角几何节点组成开放式G形连接图案，表达YuanxiangOS的Graph概念。启动画面使用接近黑色的背景、居中白色标志和YuanxiangOS字标，不使用Apple商标。标志使用内核可直接栅格化的几何轮廓，不增加运行时图片解码依赖。

## 显示架构

优先支持引导程序提供的32-bit真彩色Framebuffer，并根据Multiboot提供的宽、高、pitch及RGB通道掩码绘制。保留8-bit兼容路径。初期目标覆盖640×480至1920×1080，支持能力以引导程序实际提供的模式为准。

GRUB优先尝试自动图形模式并保留明确的高分辨率和低分辨率回退选项。自动使用启动阶段实际分辨率不等于内核独立读取EDID或初始化物理输出接口。本阶段HDMI及DP兼容依赖固件/GRUB完成显示链路初始化，不宣称实现原生GPU modesetting、DP链路训练或热插拔。

## 验收

- QEMU真彩色模式下显示连续渐变、圆角、透明Dock及原创启动标志。
- 至少验证640×480、1024×768及可用的1080p模式。
- 保留窗口拖动、焦点、关闭、最小化、最大化及恢复。
- 保留文件浏览、预览及Terminal输入。
- 记录实际Framebuffer参数，不将请求分辨率冒充实际分辨率。
- HDMI及DP物理硬件兼容性必须通过真实硬件另行验收。

## 当前实测结果

- 内核编译、链接、Multiboot检查及GRUB ISO生成成功。
- QEMU 11.0.50实测自动模式1280×800×32，Framebuffer ready和direct_color均为true。
- 另一组GRUB图形终端测试实测800×600×24，Framebuffer初始化成功。
- 640×480、1024×768、1920×1080独立模式请求未获得对应的实际分辨率，因此不能宣称这些指定模式已经通过验收。1920×1080目前是缓冲区支持上限。
- Dock启动Files和Terminal、红色关闭、黄色最小化、绿色最大化、Dock恢复窗口六项状态断言通过，降低阴影后回归测试再次通过。
- 实际截图确认连续渐变壁纸、顶部菜单栏、悬浮Dock、窗口圆角、Files及About界面正常显示。
- 原创G形启动Logo已实现，尚未单独捕获启动阶段截图。字体仍使用原有ASCII位图，暂未完成抗锯齿字体替换。
- 当前自动适配的是GRUB提供的Framebuffer尺寸及颜色格式，并非内核自主识别物理显示器。真实HDMI、DP输出、EDID自动选取原生分辨率、热插拔及原生显卡驱动仍需后续实现和硬件验证。
- 可运行测试镜像：build/pacific-test.iso。


## 高分辨率 Framebuffer 修复与运行验证（2026-12-18）

### 问题定位与修复

VirtualBox 7.2.8 使用 VBoxVGA、BIOS、128 MB 显存及 CustomVideoMode1=1920x1080x32。用户已确认 GRUB 可以枚举并设置该模式，但原系统启动后显示 640x480。旧 ISO 内的 grub.cfg 和 kernel.bin 已通过与本地文件的逐字节及 SHA256 一致性检查。原 Multiboot Header 为 flags=7、width=0、height=0、depth=32，内核没有主动回退至 640x480 的路径。

重点怀疑 GRUB 模式选择与 Multiboot 移交环节。由于未采集修复前的运行时 Framebuffer 参数，不能断言具体是哪条旧设置单独导致了回退。

修复内容：

- bootloader/grub.cfg：显式加载 all_video、gfxterm 和字体，先选择图形模式，再通过 gfxpayload=keep 保留模式，并在 multiboot 后再次设置 keep。
- kernel/kernel_entry.asm：保留图形请求标志，宽度、高度、色深偏好均为 0，由引导程序选择；保存 Multiboot 启动 Magic。
- kernel/multiboot.h：增加启动 Magic 声明。
- kernel/vga.cpp：增加 COM1（115200 8N1）与 0xE9 启动诊断，校验 Framebuffer 地址范围、尺寸、pitch、类型、位深及 RGB 掩码；非法参数输出具体原因后安全停机，缺少有效 Framebuffer 时保留传统 VGA 回退机制。
- kernel/vga.h：增加 8294400 字节（0x007E9000）RGB 后备缓冲区容量断言。
- Pacific GUI、启动 Logo、Dock 和窗口管理代码未修改。

### 独立测试镜像

- 路径：build/pacific-fhd-test.iso
- SHA256：880716d2399dc015452e0bca9017e108b30ec51b80eb63443aa9d4efab0d9376
- 使用 grub-mkrescue 打包最新 kernel.bin、grub.cfg 和 unicode.pf2 字体。
- GRUB 语法检查、重新编译、链接及 Multiboot 合法性检查通过；仅存在 idt.cpp 原有未使用变量警告。
- 原 build/yuanxiangos.iso 未覆盖，前后 SHA256 均为 a66f2d1cb948a844ad85291800c5455a1199f9ff7541d823167ddacc8ede9450。

### QEMU 11.0.50 实际启动测试

环境：Windows QEMU、标准 VGA、128 MB 系统内存、GRUB BIOS 引导。以串口实际参数及 PPM 截图像素尺寸共同验收，而非仅检查菜单文字。

| 请求模式 | 实际输出尺寸 | 实际 bpp | Pitch（字节） | 初始化 | 结果 |
|---|---|---:|---:|---|---|
| Automatic，首选 1920x1080x32 | 1920x1080 | 32 | 7680 | READY | 通过 |
| 640x480x32 | 640x480 | 32 | 2560 | READY | 通过 |
| 800x600x32 | 800x600 | 32 | 3200 | READY | 通过 |
| 1024x768x32 | 1024x768 | 32 | 4096 | READY | 通过 |
| 1280x800x32 | 1280x800 | 32 | 5120 | READY | 通过 |
| 1920x1080x24 | 1920x1080 | 24 | 5760 | READY | 通过 |

后五项采用 build/mode-*.iso 精确模式测试镜像，内核与主测试镜像一致。1280x800 和 800x600 不代表主镜像已新增独立菜单入口。

全部测试取得有效 Multiboot Magic 0x2BADB002、Framebuffer 地址 0xFD000000、type=1、RGB 通道位置 16/8/0、通道宽度均为 8。FHD 32-bit 串口记录见 build/fhd-qemu-auto.log，原始截图 build/fhd-qemu-auto.ppm 的头部为 P6、1920 1080、255，实际像素负载 6220800 字节。

### FHD GUI 回归

通过 QMP 注入实际 PS/2 鼠标事件并读取内核窗口状态，以下断言全部通过：

- 初始鼠标位置 (960,540)。
- Files 窗口打开：矩形 (480,208,960,600)，Normal 状态。
- 最大化：矩形 (0,28,1920,960)，Maximized 状态。
- 恢复普通窗口：回到原始矩形。
- 拖动：矩形变为 (580,268,960,600)。
- 最小化、通过 Dock 恢复、关闭均通过状态断言。
- 鼠标可准确到达 (1919,1079) 与 (0,0)。
- 全部交互截图均为 1920x1080，截图证据位于 build/fhd-gui-*.ppm。
- 使用 GDB 硬件断点在启动 Logo 绘制结束后截图，实际截图为 1920x1080，角落背景 RGB=(16,17,22)，中心区域 5795 个亮色像素，BOOT_LOGO_PIXEL_CHECK_PASS。证据：build/fhd-boot-logo.ppm。
- 桌面背景、菜单栏、Dock 区域分别检测到 235、27、73 种采样 RGB 颜色，通过基础非空白像素检查。
- 1920x1080 的 24-bit 与 32-bit 初始桌面截图像素 SHA256 完全一致：b6402e729b17864e2c1b12d1dd8b4660e7d0cde3cc418bfbc429d8e4b8e4adae。
- 测试期间未观察到内核崩溃；未执行穷尽性内存越界检测、连续动画闪烁评估或完整人工视觉验收，因此不宣称所有潜在绘制缺陷均已排除。

### VirtualBox 验收步骤（尚未执行）

为避免改变用户现有 test 虚拟机的配置，本次没有自动更换其 ISO 或串口设置。现有虚拟机仍保留原镜像，QEMU 通过不能替代 VirtualBox 验收。

1. 确认 test 已完全关机，保留 VBoxVGA、BIOS、128 MB 显存及 CustomVideoMode1=1920x1080x32。
2. 在存储设置中挂载 build/pacific-fhd-test.iso。
3. 如需完整启动日志，在串口设置中启用 COM1、I/O 0x3F8、IRQ4、Raw File 模式，日志路径指定为 build/vbox-fhd.log 的绝对路径。
4. 启动虚拟机，在 GRUB 中按 c，分别执行 insmod all_video 和 videoinfo，确认 1920x1080x32 存在；返回菜单选择 1920x1080。
5. 验证串口 width=0x780、height=0x438、bpp=0x20、pitch>=0x1E00、type=1、[FB] READY。
6. 使用 VBoxManage showvminfo test --machinereadable 检查 VideoMode，或者执行 VBoxManage controlvm test screenshotpng 并指定 PNG 输出路径，然后读取原始图片宽度与高度，确认 1920x1080。
7. 重复验证窗口拖动、最大化、最小化、恢复、关闭及 Safe 640x480 启动项。
8. 验收结束后可恢复原先挂载的 build/yuanxiangos.iso 及串口配置。

### 当前结论

QEMU 中 FHD 24/32-bit 与四种其他分辨率均已实际启动通过，窗口交互和启动 Logo 的专项断言已通过。现有修复能够在已测试的 QEMU 环境中正确继承高分辨率 Framebuffer。VirtualBox 原环境是否完全解决仍须实测；修复前的精确回退触发机制及真实 HDMI/DP 自适应能力尚未确认。
