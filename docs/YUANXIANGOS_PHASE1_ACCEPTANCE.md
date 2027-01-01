# YuanxiangOS Phase 1 - Core Runtime 实施与验收报告

## 1. 实施状态

Core Runtime 与 Pacific 的运行循环已经完成解耦，并通过多种固件及虚拟机环境的实际启动验证。当前成果不代表 L0-L6 全部架构已经完成。

### 核心运行机制

- kernel/runtime/system_runtime.cpp 独立负责网络轮询、网络等待者唤醒、SSH 生命周期维护、进程调度和 HLT 空闲等待。
- Pacific 通过可选 PresentationStep 回调更新界面，不再拥有 AMD64 核心运行循环。
- Desktop 和 Headless 使用同一个 AMD64 内核。
- 默认保持 Desktop，GRUB 新增 YuanxiangOS x86-64 - Headless 入口。
- 启动参数支持 yuanxiangos.mode=desktop 和 yuanxiangos.mode=headless，无效值及重复模式参数被拒绝。
- Headless 无需可用 framebuffer、GRUB 图形终端或 Pacific 初始化，跳过 GUI 专属自检和 PS/2 图形输入初始化。
- 保留 Ring 3、独立地址空间、抢占调度、系统调用和资源回收机制。
- yuanxiangos.runtime_probe=1 显式启用两个正常运行期后台测试进程。默认启动不运行此诊断任务。

### 平台兼容修复

UEFI 实际将 E1000 BAR0 分配到 0x80040000，低于旧图形 MMIO 策略的 0xC0000000 下限。新增 PhysicalMemory::reserved_range 和 Memory::validate_device_mmio，按实际物理页保留状态及 supervisor-only MMIO 映射验证资源，并保留地址宽度、对齐和边界检查。

该机制不是完整设备资源所有权管理，也不具备 IOMMU 隔离能力。其他设备未全局放宽访问范围。

### SSH 与共享 Shell

SSH Exec 改为调用与本地 Terminal、PTY 相同的 ShellSession，支持 version、netstat、ps、free、ls 等命令。保持有界输出队列、远端通道流控、退出状态和原有认证策略。

独立 AMD64 内核探针接入真实只读文件系统，修复 SystemQuery 引用 FS::find 和 FS::read 导致的链接失败，不使用伪造查询结果。

## 2. 实际验收结果

| 测试项目 | 结果 |
|---|---|
| AMD64 内核及应用构建 | PASS |
| 启动模式解析15项断言 | PASS |
| GRUB 配置语法检查 | PASS |
| BIOS ISO 与 BIOS/UEFI 混合 ISO 打包 | PASS |
| QEMU Legacy BIOS Desktop / Headless，有网卡 / 无网卡 | 4/4 PASS |
| QEMU UEFI x64 Desktop / Headless，有网卡 / 无网卡 | 4/4 PASS |
| QEMU UEFI IA32 Desktop / Headless，有网卡 / 无网卡 | 4/4 PASS |
| QEMU BIOS 正常运行期后台进程专项 | 4/4 PASS |
| QEMU UEFI x64 正常运行期后台进程专项 | 4/4 PASS |
| QEMU UEFI IA32 正常运行期后台进程专项 | 4/4 PASS |
| VirtualBox BIOS Desktop / Headless | 2/2 PASS |
| VirtualBox UEFI x64 Desktop / Headless | 2/2 PASS |
| QEMU BIOS 私有 SSH Exec / PTY，Desktop / Headless | 2/2 PASS |
| QEMU UEFI x64 私有 SSH Exec / PTY，Desktop / Headless | 2/2 PASS |
| QEMU UEFI IA32 私有 SSH Exec / PTY，Desktop / Headless | 2/2 PASS |
| 独立 AMD64 内核探针、真实文件系统及 Ring 3 ABI | PASS |

以上测试在不同实施阶段执行；后续代码变更仍需对应回归，不将所有历史测试视为最终二进制的完整验证。

QEMU 使用512MiB RAM、单vCPU、E1000或无网卡。Headless以-vga none验证没有显示设备时仍可运行。UEFI使用只读EDK2固件和临时变量存储。

后台进程专项验证两个独立Ring 3进程由正常Core Runtime循环调度，完成合法系统调用、非法访问拒绝、退出及进程回收。尚不等价于长期资源泄漏测试。

SSH 使用临时Ed25519身份及严格主机身份验证，测试合法公钥、错误公钥、错误用户名、Exec、PTY及拒绝后的合法会话恢复。测试不读取用户原有私钥，不覆盖正式部署镜像。

通用镜像未观察到SSH标识响应，并通过启动探针验证未授权进程不能调用受保护SSH接口。正式SSH服务仍必须显式配置才能启动。

## 3. 尚未完成的验收及限制

- VirtualBox BIOS及UEFI x64均已通过鼠标点击、Terminal启动、键盘输入、窗口绘制、退出及资源回收验收。连续鼠标移动及窗口拖动性能专项仍待验证。
- 30分钟以上持续运行、SSH循环收发、资源泄漏和实际功耗度量尚未完成。
- 旧i386独立构建已通过，实际运行仍需单独验收。
- LattePanda及其他真实硬件尚未验收。
- Headless目前仍有编译期GUI符号依赖，尚不是完全不链接GUI的最小内核镜像。
- Generic IPC、SMP、事件驱动设备、通用服务管理、持久存储、容器及ACPI电源管理属于后续阶段。
- SSH管理权限仍需在Phase 3从GUI应用身份迁移到可信进程能力模型。

## 4. 可重复验收入口

- tests/x86_64/boot_mode_test.cpp
- tests/x86_64/test_kernel_probe_qemu.py
- tests/x86_64/test_runtime_qemu.py
- tests/x86_64/test_runtime_vbox.py
- tests/x86_64/test_runtime_ssh.py
- sdk/build/build_runtime_test_images.py

独立测试镜像及串口日志位于build/runtime-acceptance。诊断镜像与普通镜像可能共用该目录，执行测试前必须确认是否使用--runtime-probe构建。不要将诊断镜像用于正式部署。

## 5. VirtualBox BIOS 图形交互补充验收

已通过实际鼠标点击、Terminal Ring 3启动、SDK首帧绘制、键盘输入help/version/netstat/free/ps/pwd/ls、界面输出变化、exit退出及进程和内存资源回收检查。

此前Terminal启动测试失败是旧测试夹具的Dock布局假设错误：当前1024×768桌面显示5个Dock图标，Terminal为第4个图标，而旧脚本按6个图标中的第5个位置点击。修正测试坐标后通过，无需修改内核鼠标驱动。

VirtualBox测试使用随机命名的独立临时虚拟机，Terminal交互脚本显式接收虚拟机名称、实际分辨率和实时串口日志路径，不操作用户现有test虚拟机。

VirtualBox UEFI x64补充交互验收同样通过，包含Terminal启动、绘制、键盘输入、退出及内存资源回收。BIOS及UEFI x64的Desktop/Headless均已通过启动与联网检查。

## 6. 兼容构建与稳定性补充验证

- i386：make -j4 all 编译及链接成功，生成build/kernel.bin和build/os-image.bin，仍需独立运行验收。
- AMD64 Headless BIOS：60秒SSH持续运行预验收通过，共4次周期采样及最终资源检查。总内存524160 KiB、空闲504016 KiB、已分配9568 KiB、保留10576 KiB，所有采样保持一致，进程PID清单稳定。
- 本次短时测试证明重复SSH会话未导致可观察的物理页及进程数量增长，不代表所有内核堆、Socket及长期资源泄漏问题均已排除。

### 长时间运行验收记录

计划1800秒的Headless SSH持续运行测试因AntCode单次命令1800秒硬超时限制而中断。虽然请求了1980秒执行预算，实际工具仍在1800秒强制结束整个命令，包含镜像打包、启动和认证测试耗时。

最后一次成功采样为第105次，持续运行1771.9秒（29分31.9秒）。每次采样均通过SSH网络状态、版本查询、物理内存统计和进程PID清单一致性检查，共完成420次周期查询。全部采样的总内存为524160 KiB、空闲504016 KiB、已分配9568 KiB、保留10576 KiB。

结论：已观察到接近30分钟的稳定运行，未发现被测试指标增长或SSH命令失败。但完整1800秒验收及最终资源检查未完成，因此状态为PARTIAL PASS / HARNESS TIMEOUT，不得标记为完整30分钟PASS。后续可直接从本地PowerShell运行测试脚本，避免AntCode单次命令时限。无需为此修改内核或重复执行必然超时的命令。

超时后已检查本次测试专用QEMU进程，无遗留运行实例，并清理本次临时部署目录。现有用户部署镜像及虚拟机未被修改。

## 7. 阶段迁移决定

Phase 1核心功能已经实现并通过主要功能门控，可以进入Phase 2平台基础设施建设。完整1800秒持续运行验收、旧i386运行验证、真实硬件及连续窗口拖动性能测试仍保留为开放验收项，不将其标记为通过。
