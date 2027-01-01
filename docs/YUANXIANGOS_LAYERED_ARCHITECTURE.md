# YuanxiangOS L0-L6 分层架构与演进路线

## 1. 架构决策

YuanxiangOS 将从桌面驱动型单体内核演进为分层、面向系统服务、支持独立 Headless 运行的自主 AMD64 操作系统。保留 Pacific Desktop，但桌面不再承担操作系统核心运行职责。

分层是逻辑职责、接口、权限和依赖方向的划分，并不要求每层都运行于独立地址空间，也不要求立即转换成微内核。

本文件区分当前源码事实、目标设计和待验证事项。目标设计不代表功能已经实现。

## 2. 当前架构审计结论

当前 YuanxiangOS 已具有真实的硬件访问、平台初始化、内存管理、用户态隔离、可抢占调度、网络栈、应用装载和 SDK，因此不是单纯的 GUI 程序。但尚未实现完整的 L0-L6 单向依赖架构。

关键反向依赖：

1. bootloader/grub64.cfg 的 yuanxiangos_boot 要求字体和 gfxterm 初始化成功才加载内核。
2. kernel/boot/kernel_entry64.cpp:64-69 在 UEFI 缺少可用 framebuffer 时停机。
3. kernel/kernel.cpp:26-35 在内存初始化前强制初始化 VGA，图形失败导致系统停机；82-83 行无条件进入 GUI。
4. kernel/gui.cpp:913-939 的 GUIrun 实际承担整个系统正常运行期主循环，其中包含 lwIP poll、网络等待者唤醒、用户应用更新、进程调度和 HLT。
5. kernel/net/lwip_port/adapter.cpp:138-160 在网络轮询内部维护 SSH 服务生命周期，形成网络基础设施对具体服务的反向依赖。
6. kernel/process/process64.cpp:533-564 通过 GuiIPC::owns_application(pid, 6u) 控制 SSH 管理权限，导致系统管理授权依赖桌面身份。
7. kernel/services/system_services.cpp 实际为桌面 ApplicationHost 服务，混合绘图、窗口和文件接口，不是通用 Service Manager。
8. kernel/graphics/pci.cpp 中的 PCI 枚举及 MMIO 辅助接口被 E1000、硬件诊断等非图形模块依赖。
9. kernel/memory/memory_init.cpp 将 PMM、Heap、VMM、进程初始化以及 GUI IPC 自检集中在同一初始化函数；GDT 在 AMD64 入口和内存初始化中重复初始化，需要进一步划分职责。

## 3. L0-L6 差距矩阵

状态：已实现表示源码中已存在实际实现，不代表本次重新运行验收；部分表示存在基础能力但未满足目标；待建表示当前审计未发现完整实现。

| 层级 | 当前实现 | 状态 | 目标缺口 |
|---|---|---|---|
| L0 硬件 | AMD64、RAM、PIC/PIT、PCI配置空间、E1000、Framebuffer、VirtIO GPU 2D、VBoxVGA、PS/2 | 部分 | APIC、HPET/TSC时间源体系、PCIe ECAM、现代网卡、块存储、USB、低功耗管理 |
| L1 启动平台 | GRUB Multiboot2、统一BootState、内存映射、RSDP与ACPI表校验、串口诊断 | 部分 | 无图形启动、统一平台设备模型、CPU拓扑、恢复策略、独立时间源 |
| L2 内核 | PMM/VMM、Ring 3、静态ELF进程、抢占调度、系统调用、GUI IPC和Socket等待 | 部分 | SMP、通用等待队列、进程树、通用IPC、资源域、权限能力、namespace及syscall过滤 |
| L3 基础系统 | E1000/lwIP、DHCP/DNS配置、TCP Socket、硬件随机数、只读嵌入式FS、ELF加载、显示驱动 | 部分 | VirtIO-net/blk、块设备、VFS挂载、页缓存、持久FS、通用TTY/PTY、动态链接兼容、设备生命周期 |
| L4 系统服务 | 独立Ring 3 SSH、专用SSH生命周期管理 | 部分 | init、通用服务管理器、网络/存储管理、Identity、Logging、Update、Watchdog、Container Manager |
| L5 管理接口 | SystemQuery、共享Shell、SSH管理syscall | 部分 | 统一管理协议、独立授权策略、审计、远程管理安全边界 |
| L6 应用 | Pacific、Terminal、原生gapp、SSH应用、SDK | 部分 | 无GUI后台应用启动、HTTP服务、Server Manager、Web控制台、容器工作负载 |

## 4. 目标架构及层级职责

### L0 硬件层

目标为 x86-64 CPU、RAM、TSC/HPET/APIC、ACPI、PCIe、NVMe/AHCI/eMMC、Ethernet及可选Wi-Fi。

虚拟机优先实现 VirtIO-net 和 VirtIO-blk，同时保留已工作的 E1000 和现有显示后端。真实硬件根据 PCI vendor/device ID、ACPI HID/CID、实际总线和固件资源建立支持矩阵，不将设备枚举成功视为驱动可用。

第一代 LattePanda 的 eMMC、RTL8723BS SDIO Wi-Fi、USB xHCI 是独立适配目标。SDHCI/SDIO已有基础命令与枚举测试，但尚不能据此宣称具备持久存储或Wi-Fi连接能力。

### L1 启动及平台抽象层

保留 GRUB Multiboot2 与 BIOS、UEFI x64、UEFI IA32 的现有兼容路线。现有 BootState 和规范化 MultibootInfo 继续作为迁移适配接口，逐步提供统一的内部 BootInfo。

平台层负责串口、内存映射、ACPI、CPU拓扑、PCI/PCIe资源、中断控制器、时钟源和启动配置。FrameBuffer是可选资源，而不是内核启动前提。

设计 desktop、headless、recovery 三种启动配置。默认保留 Pacific；headless 不依赖 gfxterm 或 framebuffer；recovery 禁止非必要服务及存储写入，优先串口诊断。安全关键失败不得静默降级为不隔离执行。

### L2 内核层

负责物理和虚拟内存、进程地址空间、调度、系统调用、身份与权限执行、IPC、等待队列及定时器。

现有调度器使用单个running指针，PIT divisor 11932，约100Hz；自检时间片5 ticks，交互时间片1 tick。MaxProcesses=16，MaxOwnedPages=256，用户栈与内核栈各4页。当前不具备SMP，也没有x87/SIMD上下文切换；用户态浮点访问会触发保护异常。

先将调度与Pacific解耦，再引入通用等待原语、内核事件源、独立时钟和中断抽象，之后实施每CPU调度状态、GDT/TSS、中断栈和SMP同步。不得简单增加虚拟CPU数量并宣称支持SMP。

容器路线A在L2增加进程父子关系、PID视图、mount/net/user/IPC/UTS隔离、CPU/内存/PID/I/O资源计量和限额、权限能力模型、syscall过滤。资源分组只是其中一项基础能力。

### L3 驱动与基础系统层

负责统一设备驱动接口、网卡、块存储、随机数、串口、可选显示、VFS、页缓存、文件系统、TCP/IP、DNS/DHCP、Socket、TTY/PTY、ELF加载。

现有 E1000 驱动仅匹配8086:100e，使用16条RX及16条TX描述符、2048字节缓冲，主动屏蔽网卡中断，lwIP每次轮询最多接收8帧。现有MMIO检查和DMA内存管理是基础保护，不是IOMMU隔离。

将PCI与MMIO公共机制迁移到平台/设备基础设施；图形模块和网卡均作为其消费者。VirtIO GPU 专用发现代码不能直接视为完整通用VirtIO传输实现。

存储路线：BlockDevice接口 -> VirtIO-blk -> 分区识别 -> VFS挂载 -> 只读文件系统 -> 可写持久文件系统 -> 页缓存与一致性 -> AHCI/NVMe/eMMC真机适配。

保留原有嵌入式只读FS及/Applications作为启动文件系统和恢复基础。SSH的PTY会话语义不等价于内核提供的通用PTY设备。动态链接器属于后续兼容路线，当前继续使用静态ELF64 ET_EXEC及.gapp。

### L4 系统服务层

建立独立的 YuanxiangOS Service Manager，负责系统服务的注册、依赖解析、启动、停止、监控和资源回收。初期可以由可信内核协调器管理 Ring 3 服务，待通用 IPC 和进程管理成熟后再迁移为用户态 init 服务。

目标服务包括 Network Manager、Storage Manager、Logging、Identity、SSH、Update、Watchdog、Container Manager。

服务描述符应包含名称、可执行文件、依赖项、启动条件、权限集合、资源预算、启动超时及重启策略。状态统一为 Disabled、Stopped、WaitingDependencies、Starting、Running、Stopping、Failed、Backoff。

依赖必须形成可验证的有向无环图。缺少依赖、循环依赖、启动超时及资源不足必须返回明确错误。

现有 SSHService.gapp 保留为独立 Ring 3 服务。现有启动超时为1000 ticks，约10秒；当前 attempted 标记限制重复自动启动，但没有完整的退避重启机制。后续将其纳入统一生命周期管理，同时保留无有效部署配置时禁止监听、网络就绪后启动、公钥认证、凭据所有权、一次性配置读取及监听权限检查。

建议初始重启策略为1、2、4、8、16、30秒退避，最多60秒内启动5次，超出预算进入Failed并等待管理员明确恢复。该数值是待测试的设计默认值，不是当前实现。

系统服务和桌面应用必须使用不同的生命周期模型，不通过应用窗口存在与否判断服务权限或健康状态。

### L5 统一管理接口层

建立版本化 YuanxiangOS Management API。所有管理客户端通过统一的请求结构、授权检查、服务分发和审计记录读取或修改系统状态。

接口建议包括 system.info、process.list、memory.stats、network.status、service.list、service.status、service.start、service.stop、storage.list、log.read 和 power.status。

现有 SystemQuery API、共享 gsh 和 SSHServiceStatus/Control 是迁移基础。保留现有 syscall 编号和数据结构，新增接口采用独立编号及显式版本检查。

当前 SSH 管理权限依赖 GUI 应用ID 6。这种机制必须迁移到由可信内核或服务管理器授予的进程凭据。不能仅根据 ELF Manifest 自我声明、文件名、窗口归属或调用者传入的PID授予管理权限。

建议将权限区分为 system.read、service.read、service.control、network.configure、storage.configure、log.read、power.control 等独立能力。默认拒绝，逐项授权，调用时验证真实进程身份和权限。

Pacific GUI、YuanxiangOS CLI、SSH CLI 和未来 Web 控制台共享管理接口；认证成功不自动意味着具有所有管理权限。SSH 服务对不同认证会话执行明确授权，且不得向远程会话暴露主机密钥。

管理 API 的网络暴露必须经过独立网关。默认仅本地可信 IPC；具备相应网络设施后可选择环回或指定管理网接口。远程访问必须按协议实现TLS、会话过期、权限检查、速率限制及审计；使用浏览器Cookie认证时还必须实现CSRF防护。当前不具备这些基础时不得默认开放远程管理端口。

### L6 应用层

YuanxiangOS 支持两类运行配置：

- Headless：SSH、轻量HTTP服务、原生后台任务及未来容器工作负载。
- Desktop：在相同系统核心和服务基础上添加 Pacific Desktop、Terminal、Files、Server Manager 等图形应用。

Pacific Desktop 是可选的上层消费者，不再提供操作系统核心调度循环。Web控制台同样属于可选应用。

SSH守护进程的生命周期属于L4，SSH会话及其用户命令属于L6。不得为实现分层而重复启动两个SSH守护进程。

SDK 应提供与图形环境无关的基础进程、文件、Socket、事件等待、服务状态、日志和授权接口。图形API通过独立头文件和可选能力暴露。现有 WaitEvent 实际依赖 GuiIPC，SocketWait 则支持专用网络阻塞等待；两者不能被视为已经具备通用等待机制。

保留 ABI 0x00040000、Manifest V1及136字节结构兼容性。未来扩展后台任务和服务元数据时使用版本化新结构，不破坏现有.gapp格式。现有明确受信的Ring 0兼容测试模块不得扩大为普通应用的默认执行方式。

## 5. 跨层约束

### 5.1 依赖方向

L6通过L5管理接口请求系统操作，L5调用L4服务，L4通过受控系统接口使用L2/L3能力，L2/L3依赖L1平台设施，L1访问L0硬件。

L2与L3通过明确的内核原语、驱动注册和事件接口协作。允许事件通知向上返回，但不允许底层直接依赖特定上层应用。服务不得由网络驱动或GUI循环隐式驱动。

不得为了形式上的分层一次性移动所有文件。先消除依赖，再逐步整理目录和命名空间。

### 5.2 低功耗

第一阶段保留100Hz PIT及已验证的HLT路径，将系统空闲决策从GUI移到独立核心循环。检查待处理事件与进入idle之间的竞争，避免丢失唤醒；单核情况下可使用受控的中断屏蔽及sti; hlt序列。

后续引入单调时钟、TSC校准及可靠回退、APIC/HPET或适当的替代时钟、按需定时器、设备中断和有界延迟处理。网络及磁盘I/O最终应由事件驱动，而不是永久高频扫描。

ACPI C-state/P-state、CPU idle、温度和功耗监测必须基于实际CPU能力和固件接口实施。发现FADT、DSDT、SSDT不代表已实现AML解释器或电源管理。

度量至少包含idle时间占比、每秒唤醒次数、CPU时间、网络轮询次数、IRQ次数、内存占用、服务启动延迟、GUI帧率及真实设备功耗。QEMU/VirtualBox的宿主CPU占用不能直接作为LattePanda实际功耗。

### 5.3 安全、日志及恢复

统一早期串口输出和运行期有界日志缓冲，记录模块、严重程度、时间、服务及事件标识。敏感凭据禁止写入日志。后续实现持久日志时设置容量和轮转策略。

用户态故障应隔离并回收资源；关键内核故障必须安全停止或进入下一次恢复启动。网络、显示和非关键设备缺失不得破坏基础内核启动。

DMA缓冲必须具备明确所有权、地址限制、边界校验、同步和设备停止后的释放顺序。设备支持热插拔前不得声称可安全动态卸载。IOMMU可用时进一步提供设备DMA隔离。

Update服务应在持久存储和可信镜像验证成熟之后实施。更新必须支持完整性验证、失败回退和恢复启动，不可直接覆盖当前唯一可启动镜像。

## 6. 原生容器远期设计（暂缓，不属于当前实施范围）

容器目标为自主YuanxiangOS原生隔离运行时，不等价于直接运行Linux Docker镜像。

依赖建设顺序：进程树和可回收资源域 -> VFS挂载及每进程文件视图 -> 通用IPC与网络对象 -> PID/mount/net/user/IPC/UTS范围隔离 -> CPU/内存/PID/I/O计量和强制限额 -> 权限能力和syscall过滤 -> Container Manager。

验收必须包含跨容器进程不可见、文件越界拒绝、IPC及网络隔离、资源超额限制、权限提升拒绝、syscall违规拒绝和退出后资源回收。任何一项缺失都必须明确标记，不得使用进程分组冒充完整namespace/cgroup。

若将来要求运行OCI Linux镜像，还需要独立实现Linux syscall ABI、动态链接器、兼容文件系统及用户态运行时等能力，并验证镜像中的实际程序。该兼容路线不作为当前YuanxiangOS原生容器第一阶段的完成条件。

## 7. 分阶段实施路线

### Phase 1 - Core Runtime 与 Pacific 解耦（最高优先级）

目标：同一个AMD64内核支持Desktop和Headless，不依赖GUI维持网络、SSH或用户进程运行。

1. 新增 kernel/runtime/system_runtime.h 和 system_runtime.cpp，建立独立系统主循环。
2. 将 GUI::run 中的网络轮询、网络等待者唤醒、进程调度、空闲等待迁移至 Core Runtime，保持原有调用顺序和有界执行预算。
3. Pacific只提供初始化、单步更新及呈现接口，不再拥有系统主循环。保留必要的旧版i386兼容入口。
4. 引入可信启动配置解析，支持 yuanxiangos.mode=desktop、yuanxiangos.mode=headless。默认desktop；无效参数明确报告，禁止隐式放宽安全策略。
5. 修改AMD64入口和GRUB配置，允许Headless在缺少Framebuffer、gfxterm或字体时启动；保留原有图形模式菜单及BIOS/UEFI引导模块。
6. 独立初始化串口、内存、进程、文件系统、网络和SSH。仅Desktop分支初始化显示、PS/2图形输入和Pacific。核对VGA初始化中隐藏的串口或内存依赖，不能简单调整顺序。
7. 将SSH生命周期维护从lwIP轮询中迁出，由Core Runtime中的独立服务协调阶段调用；保留网络就绪条件和现有凭据策略。
8. 分离GUI专属自检与核心自检，保留PMM、VMM、ELF、Ring 3、抢占、保护异常和资源回收验证。检查Headless不依赖窗口注册。
9. 添加独立后台进程测试，验证无GUI环境下调度、SocketWait、定时器以及退出后的资源回收。

预计涉及 kernel/kernel.cpp、kernel/gui.cpp、kernel/gui.h、kernel/boot/kernel_entry64.cpp、kernel/boot/boot_info.*、kernel/memory/memory_init.cpp、kernel/net/lwip_port/adapter.cpp、bootloader/grub64.cfg、Makefile.x86_64 和相关测试及SDK构建脚本。

必须保留默认Desktop体验、10ms交互时间片、输入抢占、现有SSH行为以及现有构建命令。第一阶段不引入SMP、持久存储和容器，避免同时改变过多核心机制。

### Phase 2 - 平台及设备基础设施

建立独立的PCI、MMIO、DMA、IRQ和Clock抽象。原Graphics命名空间可暂时保留兼容转发接口。

按顺序引入设备资源登记、通用VirtIO PCI Transport、VirtIO-net、中断驱动网络、VirtIO-blk、可靠单调时钟、APIC/IOAPIC及CPU拓扑。保留PIC/PIT和E1000作为已知兼容路径。

完成设备发现与驱动绑定分离，记录设备ID、功能、资源及驱动初始化失败原因。随后实现设备停止、DMA静默、资源释放及受支持设备热插拔。

### Phase 3 - 服务管理与统一权限

实现可信init协调器、通用Service Manager和进程权限能力。将SSH作为第一个迁移服务，再引入Network Manager、Logging、Identity及Watchdog。

将SSH管理权限从GUI应用ID切换为可信进程能力，保留原49/50号syscall兼容接口。新增通用管理API和本地串口CLI，使Headless能够查询和管理服务。

将Terminal和SSH Shell统一到共享管理客户端，给不同认证身份授予不同权限。未授权请求必须被拒绝并审计。

### Phase 4 - 存储、VFS及系统运行环境

使用VirtIO-blk建立块读写、分区识别及错误传播。将现有嵌入式只读FS作为VFS的一个文件系统后端。

引入文件描述符、挂载点、每进程文件视图、页缓存、可写持久文件系统、Storage Manager以及持久配置和日志。增加通用TTY/PTY和IPC机制。

所有磁盘写入测试首先使用独立测试镜像，禁止默认写入宿主磁盘或LattePanda现有Ubuntu eMMC。

### Phase 5 - SMP、事件驱动及低功耗

建立每CPU运行状态、AP启动、每CPU GDT/TSS、调度队列、锁、TLB shootdown及中断亲和性。安全支持FPU/SIMD上下文后再开放相应用户态ABI能力。

实现通用等待队列、事件通知、按需定时器、网络和磁盘中断驱动、空闲状态度量。根据平台能力逐步启用C-state/P-state和温度功耗监测，不在缺乏验证时直接写入电源控制寄存器。

原生容器路线已移出当前实施计划。Phase 5 完成后直接进入 Phase 7，暂不实施容器专用 namespace、资源限额体系、Container Manager 或原生容器包格式。保留现有进程隔离、权限检查和资源回收机制。

### Phase 7 - 完整管理与应用生态

实现Server Manager、轻量HTTP服务及受控Web管理控制台。完善TLS、身份会话、审计和速率限制。实现Update服务、镜像校验及恢复启动。

根据真实负载再扩展动态链接、POSIX兼容或异构计算设备支持，不将这些能力作为基础系统的强制依赖。

## 8. 第一阶段验收矩阵

以下是计划验收标准，尚未执行本轮代码修改或运行测试。

| 验收项目 | 必须满足的条件 |
|---|---|
| AMD64构建 | 原all64、grubiso、sshiso、sshhybridiso入口保留且成功构建，ELF64及Multiboot2检查通过 |
| BIOS Desktop | QEMU和VirtualBox正常进入Pacific，图形、鼠标、键盘、窗口、Terminal无行为回归 |
| UEFI Desktop | 保留UEFI x64与IA32现有引导兼容性，实际运行验证分别记录 |
| BIOS Headless | QEMU无显示设备启动，串口出现核心运行就绪标记，用户进程正常调度 |
| UEFI Headless | 无可用Framebuffer时仍可初始化核心、文件系统及支持的网络设备；分别验收UEFI x64和IA32 |
| 通用镜像 | 无有效SSH部署配置时不监听SSH端口，Headless和Desktop均满足 |
| 私有SSH镜像 | 两种模式均能等待DHCP、建立SSH连接、通过公钥认证并执行共享Shell命令 |
| 安全回归 | 错误密钥、错误用户名、非法用户指针、跨进程资源访问均被拒绝；GUI关闭不扩大权限 |
| 无网卡 | 核心正常启动，SSH保持未就绪状态，串口明确提示，无无限等待 |
| 用户进程 | 保留UserProbe双进程执行验证，最多256次调度循环，两个进程均正常退出、退出码0、调度次数至少2且回收后物理页计数恢复 |
| 调度 | 保留启动自检5 ticks和Desktop运行期1 tick时间片语义；Headless调度不调用GUI更新 |
| 稳定性 | 建议新增30分钟Headless空闲及SSH收发测试，记录页数、进程数、Socket占用及空闲唤醒次数 |
| GUI解耦 | 运行时网络轮询、等待者唤醒和dispatch_one不再由GUI拥有；GUI缺失不影响核心服务 |
| 兼容构建 | 保留旧i386独立构建，不以AMD64重构为由删除历史兼容路径 |

验收报告必须区分源码检查、编译通过、宿主单元测试、QEMU通过、VirtualBox通过、LattePanda真机通过。未执行项目标记为未验证。

## 9. 最终判断及当前里程碑

当前里程碑：完成源码架构审计与目标分层设计。尚未实施上述运行时迁移。

下一里程碑：Phase 1 Core Runtime。它是后续系统服务、真正Headless、设备抽象、统一管理和容器功能的共同基础。

在Phase 1通过验收之前，不建议大规模调整项目目录、重写调度器或同时引入容器运行时。架构是否成立以实际调用依赖、权限边界和可重复运行测试判断，而不是目录名称判断。


## 10. Phase 1 实施进展

Core Runtime与Pacific运行循环已完成解耦。Desktop及Headless共享同一个AMD64内核，已通过QEMU BIOS、UEFI x64、UEFI IA32启动矩阵、正常运行期后台进程矩阵、VirtualBox启动矩阵及三种固件下的SSH Exec/PTY验收。

详细源码变化、通过项目和待验收项目见 YUANXIANGOS_PHASE1_ACCEPTANCE.md。Phase 1仍需完成剩余兼容及稳定性验收。第2、3节为重构前审计基线，不应直接视为当前实现状态。

Phase 2将继续推进平台及设备基础设施，逐步消除非图形模块对Graphics命名空间的依赖。现有MMIO资源检查是该阶段的基础，但不能视为完整通用设备管理体系。

## 11. Phase 2 平台基础设施实施进展

PCI配置空间访问、设备枚举及原有MMIO范围策略已迁移到kernel/platform，命名空间为YuanxiangOS::Platform。E1000、SDHCI及硬件诊断不再直接依赖Graphics的PCI/MMIO接口；现有显示驱动通过兼容别名继续使用原有接口。

本子阶段已通过AMD64及i386编译，QEMU BIOS和UEFI x64共8组Desktop/Headless运行期后台进程及网络回归。

下一子阶段将VirtIO PCI Transport、通用DMA缓冲和Split Virtqueue机制独立于GPU驱动。必须保留设备重置确认、DMA缓冲隔离与失败后的资源保留策略，再引入VirtIO-net和VirtIO-blk。目前尚不能将现有GPU专用VirtIO协议实现视为通用VirtIO设备支持。

### Phase 2 VirtIO Transport实施及专项验收

- 已将VirtIO PCI Transport从Graphics迁移至kernel/drivers/virtio，并保留旧接口兼容层。
- 设备发现支持显式现代VirtIO PCI Device ID，特性协商支持调用方指定必要设备特性及最小队列数量。GPU继续使用0x1050、两个队列及原有VERSION_1协商策略。
- AMD64及i386编译通过。
- 新增test_runtime_qemu.py --mode desktop --virtio-gpu专项测试，强制检查VirtIO GPU 2D scanout ACTIVE，禁止将普通Framebuffer回退视为GPU成功。
- BIOS VirtIO GPU专项验收2/2通过，覆盖有网卡及无网卡场景。
- UEFI x64无网卡VirtIO GPU专项未通过：60秒内未出现GPU scanout成功标记，其余必需运行标记已出现。有网卡专项尚未执行。
- 当前优先定位UEFI设备资源映射及GPU初始化差异，不降低验收标准，不扩大未经验证的MMIO访问权限。Phase 2仍处于实施中，通用DMA、Split Virtqueue、IRQ及Clock基础设施尚待完成。

### 验收构建流程修正

发现独立运行验收镜像脚本此前仅执行ISO打包，未主动重新编译内核，导致新增PCI诊断代码未进入实际启动镜像。现已修正build_runtime_test_images.py，在打包前自动执行AMD64内核、应用及按需EFI引导镜像构建。

已确认最新内核包含6项新增诊断字符串，并通过ISO提取文件与编译内核的SHA256一致性检查，校验值为8FDBFA37BB886834FB68D0BF6A672B8B9EC5E598C66B4D0EB7DF8452C942AE1E。

此前未包含最新PCI诊断的UEFI运行结果不能用于判断64位BAR或者Capability拒绝的具体根因。需要基于本次已核验的新内核重新执行专项测试。

### Phase 2：64位PCI MMIO资源映射需求

已通过最新内核的实际QEMU运行日志确认UEFI VirtIO GPU初始化失败根因，而非GPU协议、DMA队列或特性协商错误。

| 项目 | BIOS | UEFI x64 |
|---|---|---|
| PCI Vendor/Device | 0x1AF4/0x1050 | 0x1AF4/0x1050 |
| BAR2低32位 | 0xFE80000C | 0x0000000C |
| BAR3高32位 | 0x00000000 | 0x000000C0 |
| BAR2实际物理基址 | 0xFE800000 | 0xC000000000（768 GiB） |
| VirtIO Capability | Common、Notify、ISR、Device | Common、Notify、ISR、Device |
| GPU初始化 | 通过2/2 | Stage 01拒绝4 GiB以上BAR |

当前YuanxiangOS物理内存管理及设备MMIO验证主要覆盖4 GiB以内资源。UEFI分配的64位PCI BAR不应被当作普通RAM，也不应通过截断地址或放宽现有身份映射检查解决。

Phase 2增加AMD64专用设备MMIO虚拟地址窗口设计：支持64位设备物理地址、独立虚拟地址分配、Supervisor-only、Writable、NX及设备缓存属性，所有用户地址空间保持内核映射隔离。普通PMM和DMA分配仍保持现有4 GiB边界，i386继续沿用原有设备地址限制。

在完成安全映射及资源边界验证前，保留UEFI软件Framebuffer回退，不将64位MMIO或UEFI VirtIO GPU标记为已实现。

#### 64位设备MMIO实现约束

- MMIO虚拟窗口初步选择独立PML4 Slot 2，起始虚拟地址0x0000010000000000，与Slot 0低地址内核身份映射、Slot 1私有用户空间完全分离。先审查现有地址空间创建及销毁机制，再确定最终窗口布局。
- 初始窗口容量限制为16 MiB，仅映射实际设备寄存器所需页面，不映射整个高物理地址空间。
- 内核页表预建共享窗口根节点，确保已经创建及后续创建的用户地址空间都能继承Supervisor-only映射，用户空间销毁不得释放共享设备页表。
- 使用CPUID MAXPHYADDR检查物理地址有效位数，按实际CPU支持情况配置NX；设备映射采用Writable、CacheDisable、WriteThrough，不设置User标记。
- 保留完整64位启动内存地图信息，检查设备页范围是否与RAM或其他禁止映射区域冲突。不得以PMM管理范围之外作为设备资源合法性的唯一依据。
- PCI BAR解析及资源长度检查属于Platform层；设备地址映射属于Memory层；VirtIO Transport只消费经过验证的设备虚拟地址。禁止64位BAR地址截断。
- 第一版设备映射采用固定容量、主上下文调用、系统生命周期内持有模式；不支持设备热插拔、动态BAR重分配及SMP并发映射。重复映射相同物理页时复用已有映射，失败时不得暴露半完成映射。
- 保持普通RAM分配及DMA缓冲区低于4 GiB。本阶段不扩大PMM管理范围，也不声称已具备IOMMU隔离能力。
- 验收必须包括地址溢出、非规范虚拟地址、RAM冲突、用户权限、缓存属性、重复映射、页表资源回收和高物理地址完整性检查；合成测试地址仅检查页表，不直接访问不存在的设备。

当前UEFI普通VGA及Headless运行基线4/4通过，覆盖有网卡、无网卡及后台Ring 3进程执行回收。检查点20261223-114238774已建立。下一步实施上述映射基础设施，再恢复UEFI VirtIO GPU专项验收。

#### 64位设备窗口实施进度

第一阶段已完成：独立PML4 Slot 2、16 MiB设备虚拟窗口、共享Supervisor页表预分配、CPUID物理地址宽度检测及NX能力启用。AMD64编译通过，BIOS和UEFI x64共8组Desktop/Headless运行回归通过。VMM自检已验证合成高物理地址保留、Supervisor权限、缓存属性及用户地址空间生命周期，未直接访问合成设备地址。

第二阶段正在实现高物理地址MMIO映射接口。真实PCI BAR资源长度确认、资源归属验证及驱动接入仍待完成。Firmware内存地图冲突检查不等价于PCI资源归属证明；不得将缺少RAM冲突直接视为任意高物理地址均可访问。UEFI VirtIO GPU仍需实际运行验收。

#### 64位PCI MMIO实际运行验收通过

已实现Platform层PCI Memory BAR资源解析、32/64位BAR尺寸探测、原始BAR寄存器恢复以及Capability访问边界验证。Memory层提供独立16 MiB设备虚拟地址窗口，高物理地址不再被截断或要求身份映射。

实际UEFI VirtIO GPU运行结果：

- BAR物理地址：0x000000C000000000（768 GiB）。
- BAR资源长度：0x4000（16 KiB）。
- 映射虚拟地址：0x0000010000000000（1 TiB）。
- Common Config：0x0000010000001000。
- Notify Config：0x0000010000003000。
- 实际完成VirtIO GPU 2D scanout初始化，GUI-PERF确认使用virtio-gpu-2d后端，并非软件Framebuffer回退。

本轮验收结果：AMD64及i386编译通过；QEMU BIOS VirtIO GPU专项2/2通过；UEFI x64 VirtIO GPU专项2/2通过；普通Desktop/Headless运行回归8/8通过，运行场景共12/12通过。

当前实现仍限定单核、主上下文、固定容量及系统生命周期内设备映射。PCI热插拔、动态BAR重分配、完整ACPI PCI Root Bridge资源管理、IOMMU、物理硬件验收尚未完成。i386仅通过编译验收。

Phase 2继续实施通用DMA缓冲区、Split Virtqueue、IRQ及Clock平台抽象，不提前标记整个Phase 2完成。

#### 通用DMA及Split Virtqueue实施进度

通用Platform::DmaBuffer已实现连续物理页分配、清零、对齐、低于4 GiB的设备地址限制、CPU映射检查、显式发布、内存屏障及未确认设备停止时的缓冲区隔离。AMD64启动自检通过，BIOS和UEFI x64共8组Desktop/Headless运行回归通过。i386编译通过。

当前开始实现共享Virtio::SplitQueue。第一版限定最多64项描述符、每队列单个在途请求链、轮询完成模式，并检查描述符地址范围、链路循环、完成ID及长度。暂不支持多请求并发、Packed Ring、EVENT_IDX、间接描述符和IRQ完成通知。

下一步进行模拟队列自检，再将VirtIO GPU迁移至共享SplitQueue及DmaBuffer，继续执行真实BIOS及UEFI GPU专项测试。随后迁移E1000 DMA分配，并建设VirtIO-net和VirtIO-blk所需的共享基础设施。Phase 2仍处于in_progress。

#### Split Virtqueue独立运行自检完成

共享SplitQueue已经通过AMD64启动自检，覆盖无效队列编号、DMA缓冲区发布状态、描述符越界、循环链路、重复提交、130次请求及环形槽位回绕、超长设备完成响应拒绝，以及模拟设备停止后的物理页完整回收。

本轮AMD64及i386编译通过，BIOS和UEFI x64的Desktop/Headless运行回归共8/8通过，全部场景强制检查DMA和VIRTQUEUE自检成功标记。

当前自检使用普通内核内存模拟设备，不代表真实VirtIO硬件队列迁移已完成。下一步将GPU Control Queue、Cursor Queue、Command Buffer及Framebuffer Backing迁入共享基础设施，再执行真实VirtIO GPU四组专项运行验收。Phase 2继续保持实施中。

#### VirtIO GPU共享基础设施迁移完成

VirtIO GPU已使用共享Virtio::SplitQueue管理Control Queue和Cursor Queue，并使用Platform::DmaBuffer管理Command Buffer及Framebuffer Backing。GPU驱动不再直接调用PhysicalMemory::allocate/release，也不再自行维护描述符环、Available Ring及Used Ring。

保留GPU命令协议、Fence匹配、响应类型、响应长度、轮询超时及软件Framebuffer回退机制。DMA资源准备完成后才启用PCI Bus Master；设备停止时必须确认VirtIO Reset及Bus Master关闭，未确认停止的DMA缓冲区不得回收。

本轮AMD64及i386编译通过；BIOS VirtIO GPU专项2/2通过；UEFI x64 VirtIO GPU专项2/2通过；普通Desktop/Headless运行回归8/8通过。共12/12组QEMU运行场景通过，全部包含DMA及VIRTQUEUE启动自检。UEFI实际使用0xC000000000高物理BAR及0x10000000000设备虚拟映射，GUI-PERF确认virtio-gpu-2d后端实际运行。

当前尚未完成真实设备异常重置注入、长时间GPU压力测试及物理硬件验收。下一步迁移E1000 DMA缓冲区，并建立独立Clock及IRQ平台接口。Phase 2仍处于实施中。

#### E1000共享DMA迁移

E1000 RX/TX描述符及数据缓冲区已迁移至Platform::DmaBuffer，不再直接调用PhysicalMemory::allocate/release。保持16项RX/TX描述符及2048字节数据缓冲区布局，明确区分CPU访问地址与设备DMA地址。新增DMA发布状态、Bus Master启用确认以及初始化失败后的设备重置和资源隔离策略。

AMD64及i386编译通过。BIOS及UEFI x64普通Desktop/Headless运行回归8/8通过，UEFI VirtIO GPU专项2/2通过。网络场景已验证共享DMA启用、E1000链路就绪及DHCP地址获取。真实设备异常重置注入及物理硬件验收尚未完成。

下一子阶段将PIT时钟及PIC中断控制从Process Manager和IDT实现中抽离，建立Platform Clock与IRQ接口。保留现有100 Hz时钟、10 ms标称Tick周期、IRQ0调度及旧系统调用ABI。暂不切换APIC、HPET或SMP，先完成现有硬件后端的职责分离。

E1000 DMA迁移后的真实SSH专项验收已补齐：BIOS和UEFI x64共4/4组Desktop/Headless一次性部署测试通过，覆盖TCP双向通信、公钥认证、严格主机身份验证、Exec、交互PTY、共享ShellSession、错误身份拒绝及会话恢复。

Clock与IRQ平台接口现已进入接入阶段，沿用8254 PIT及8259 PIC后端。后续必须重新验证Ring3时间片抢占、用户态Tick ABI、网络超时、输入中断及Headless运行，编译成功不等于平台时钟及中断运行验收完成。

#### Clock及IRQ平台抽象初步验收

Clock负责100 Hz PIT时钟初始化、64位单调Tick计数、32位兼容时间接口及回绕安全的时间计算；IrqController负责8259 PIC初始化、IRQ屏蔽控制、级联中断管理、伪中断识别及EOI确认。Process Manager不再直接编程PIT或维护独立时钟计数，GPU及lwIP已直接使用Platform Clock。

AMD64及i386编译通过。新增Clock启动自检已通过BIOS Desktop/Headless四组运行验收，确认真实时钟递增、Ring3抢占及旧Tick接口一致性。继续补齐UEFI、GPU、SSH和实际键鼠交互验收。

本阶段仍使用单核PIT/PIC后端，不代表APIC、IOAPIC、HPET、MSI/MSI-X或SMP已经实现。Phase 2保持in_progress，后续继续推进VirtIO设备支持及平台依赖收敛。

#### Clock及IRQ平台抽象QEMU验收完成

AMD64及i386编译通过。BIOS及UEFI x64普通Desktop/Headless运行回归8/8通过，VirtIO GPU专项4/4通过，真实SSH专项4/4通过。本轮共16组QEMU运行场景通过。

已验证Platform Clock真实递增、32/64位时间接口一致性、Ring3时间片抢占、后台任务执行与回收、GPU设备请求、lwIP DHCP及SSH双向通信。VirtualBox实际键鼠及Terminal交互专项仍待补齐。

下一步推进VirtIO-net。保持E1000作为兼容网卡，沿用Net::Link统一以太网帧接口。首版VirtIO-net采用现代PCI Transport、VIRTIO_F_VERSION_1及必要MAC特性，关闭暂未实现的Offload、Mergeable RX Buffer、Packed Ring和Event Index，先完成轮询模式的真实DHCP及TCP验收，再建设多描述符并发及中断驱动能力。

#### VirtIO-net第一版实施约束

- 使用现代PCI设备0x1AF4:0x1041及共享VirtIO PCI Transport，不实现Legacy I/O Port VirtIO传输。
- RX Queue 0、TX Queue 1，复用SplitQueue及DmaBuffer。首版采用单在途请求链及有界轮询，不将该模式描述为高吞吐或中断驱动网络。
- 保留1514字节最大以太网帧及Net::Link现有接口；设备协议头与以太网帧分离，严格校验RX完成长度。
- RX/TX DMA缓冲区不能在设备仍拥有描述符时被覆盖或释放；超时、无效完成及设备停止失败必须进入安全隔离路径。
- 特性协商只启用已实现的设备能力，确认现代VirtIO网络头布局；暂不支持Checksum/GSO/TSO卸载、多队列及Mergeable RX Buffer。
- 必须保留E1000，且单次启动只注册一个活动Link驱动；禁止未停止DMA的网卡继续参加链路切换。
- 专项验收使用QEMU virtio-net-pci-non-transitional替换E1000，强制检查VirtIO-net设备就绪、DHCP、真实TCP、SSH Exec及PTY。BIOS和UEFI均需覆盖Desktop和Headless，不接受E1000回退作为VirtIO-net通过依据。

当前仅建立协议定义和驱动接口，尚未实现VirtIO-net实际设备收发，Phase 2仍保持in_progress。

Clock及IRQ平台抽象已补齐VirtualBox实际运行验收：BIOS及UEFI Desktop/Headless共4/4通过，其中Desktop真实Terminal启动、鼠标点击、键盘输入、画面更新、退出及进程资源回收2/2通过。验收仅使用脚本创建的独立临时虚拟机。

#### VirtIO-net驱动接入实施

新增kernel/net/virtio_net.cpp，设计为现代PCI设备的轮询式以太网驱动，复用Platform PCI、MMIO、DMA、Clock及Virtio SplitQueue。通过Net::Link接入现有lwIP，不直接依赖Pacific桌面。初始版本要求MAC和STATUS特性，使用一条RX请求链及一条TX请求链，TX采用有界同步完成等待，保留DMA发布及设备停止确认规则。

标准启动保留E1000优先选择策略，无可用E1000时尝试VirtIO-net。不支持运行期间自动网卡切换。后续必须补齐设备注册失败处理、异常重置注入、多RX缓冲区、异步TX及中断驱动能力。当前尚待实际VirtIO-net启动、DHCP及SSH专项验收，Phase 2仍保持in_progress。

#### VirtIO-net专项运行验收（2026-12-23）

状态：首版现代VirtIO-net驱动已实现并通过实际QEMU运行验收，不再仅为编译通过。

- AMD64完整构建、链接、Multiboot2格式检查及i386兼容构建：通过。
- 现代VirtIO-net PCI设备：BIOS/UEFI x64 × Desktop/Headless，共4/4通过，明确检查VirtIO-net初始化、Platform DMA、SplitQueue及DHCP地址获取，禁止E1000回退造成假阳性。
- 同轮无网卡启动：4/4通过。
- 私有SSH部署：BIOS/UEFI x64 × Desktop/Headless，共4/4通过。验证真实TCP双向通信、严格主机身份验证、授权公钥认证、非法密钥及用户拒绝、Shell命令、交互PTY与会话恢复。
- E1000及无网卡兼容回归：8/8通过。
- 本轮运行测试共20个场景通过，包含重复无网卡回归场景；两种启动模式均通过后台Ring3进程执行及回收验收。
- 独立验收镜像由WSL Ubuntu执行sdk/build/build_runtime_test_images.py --runtime-probe --hybrid生成，Windows Python执行QEMU和SSH测试。
- 尚未完成：多RX缓冲区、异步TX、中断驱动、动态设备切换、异常重置注入、吞吐量及长期压力测试、真实硬件验收。

至此E1000、VirtIO-net及VirtIO GPU已使用公共平台基础设施，VirtIO传输层及DMA队列不再局限于图形设备。下一步建设L3通用块设备接口与VirtIO-blk，为后续分区管理、VFS及持久化文件系统提供基础。Phase 2仍为实施中。

#### 下一实施单元：通用块设备与VirtIO-blk

实施顺序：
1. L3 BlockDevice统一接口：设备标识、容量、扇区大小、只读属性、请求结果及严格LBA边界检查，禁止上层直接访问PCI或DMA。
2. 现代VirtIO-blk驱动：复用VirtioPCI、SplitQueue、DmaBuffer与Clock，首版使用有界同步请求及单请求链。
3. 安全生命周期：特性协商、设备复位、DMA资源回收或隔离；设备缺失、只读媒体和请求失败均不得导致正常系统启动失败。
4. 独立RAW磁盘专项验收：预置确定性数据，读取指定LBA并逐字节验证，测试首尾扇区、越界拒绝及只读属性；后续增加显式读写、Flush和重启持久化测试。
5. BIOS/UEFI及Desktop/Headless回归，保留现有Boot Module文件访问路径。

当前实施状态：in_progress。上述存储能力尚未实现，不计入已完成能力。

#### L3 BlockDevice接口实施

新增kernel/storage/block_device.h及block_device.cpp，定义稳定设备ID、固定容量注册表、设备几何参数、在线状态、读写及Flush操作契约。接口在调用驱动前统一验证LBA范围、传输扇区数量、缓冲区容量、只读属性及忙状态，避免整数溢出。所有调用限定单核内核主上下文，尚未提供用户态磁盘访问、动态卸载或热插拔。

新增VirtIO-blk协议定义及驱动公共接口。初始实际驱动将执行强制只读策略，即使底层介质允许写入也不会发出写请求。通用BlockDevice定义的write及flush能力不代表真实磁盘写入已经实现。现有FS及Boot Module访问路径保持不变。该实施单元仍为in_progress。

BlockDevice独立宿主单元测试已通过，包括设备登记、重复名称拒绝、稳定ID、注册容量限制、LBA越界与溢出防护、缓冲区容量、只读策略及错误传播。接口已通过AMD64内核编译链接。

首版VirtIO-blk采用现代PCI Device ID 0x1042，通过公共VirtioPCI Transport、SplitQueue、DmaBuffer及Clock实现有界同步读取。通用传输层新增可选设备特性协商，保留旧GPU与网卡调用契约。驱动读取64位容量，接受512字节逻辑扇区，单次最多8扇区；使用请求头、数据及状态三段描述符链。设备几何变化时停止后续I/O，不继续使用旧容量。请求失败且无法确认设备已停止时隔离DMA资源。

初始驱动无写请求实现，所有注册设备均强制只读，无论宿主介质是否可写。暂不支持4KiB逻辑扇区、多磁盘绑定、动态容量调整、异步请求、Flush及持久化文件系统。无块设备不影响现有启动流程。真实磁盘数据读取、边界及异常路径仍待专项验收，不提前标记完成。

#### VirtIO-blk只读存储专项验收完成（2026-12-23）

- AMD64及i386构建通过，BlockDevice宿主单元测试通过。
- 真实现代VirtIO-blk设备：BIOS/UEFI x64 × Desktop/Headless × 宿主只读/可写介质，共8/8通过。
- 每组使用独立4 MiB RAW磁盘，共8192个512字节扇区，预置确定性数据。
- 验证64位容量读取、首尾LBA、跨扇区读取、最大4096字节单次传输、缓冲区边界、整数溢出及越界拒绝。
- 每组执行160次重复多扇区请求，覆盖SplitQueue环形槽位回绕，并逐字节验证返回内容。
- 所有场景均验证Guest只读策略，拒绝write和flush操作，即使宿主介质可写也不会发出磁盘写请求。
- 8组测试退出后完整RAW镜像SHA256均保持不变，确认测试介质未被修改。
- 块设备诊断仅通过yuanxiangos.block_probe=1显式启用，正式启动配置保持不变。

当前L3已具备经过QEMU实际验证的通用块设备接口和现代VirtIO-blk只读后端。尚未实现磁盘写入、Flush、持久化文件系统、分区识别及VFS挂载。Phase 2仍在实施中，接下来完成共享传输回归及设备资源登记、驱动绑定分离等平台基础设施。

#### 下一实施单元：平台设备资源登记及驱动绑定

实施状态：in_progress。

1. 在Platform层建立统一PCI设备清单，记录BDF、Vendor/Device ID、Class/Subclass及设备发现状态。
2. 建立设备资源登记和驱动绑定状态，明确Discovered、Probing、Active、Failed、Quarantined等生命周期，防止多个驱动重复占用同一设备。
3. 将E1000、VirtIO-net、VirtIO GPU、VirtIO-blk逐步接入统一设备登记机制，保持现有可用驱动及公共接口。
4. 资源探测仅在设备尚未绑定或已确认停止时执行，禁止对活动设备重新探测BAR长度或随意变更PCI Command。
5. 先完成设备登记单元测试，再执行BIOS/UEFI及Desktop/Headless组合设备验收。
6. 本单元完成后继续建设中断驱动网络、APIC/IOAPIC及CPU拓扑。设备登记不等于实现热插拔、IOMMU或SMP。

VirtIO-blk引入后的共享基础设施回归已完成：E1000及无网卡8/8、VirtIO-net及无网卡8/8、真实VirtIO GPU 4/4，共20/20组QEMU运行场景通过。全部覆盖BIOS及UEFI x64，普通启动未触发块设备专项诊断。结合此前8组真实块设备专项测试，当前存储实施单元累计28组运行场景通过。

#### Platform DeviceRegistry核心实现及单元验收

新增kernel/platform/device_registry.h及device_registry.cpp，建立最多256个PCI设备的启动生命周期注册表。使用稳定DeviceId与PCI BDF识别设备，支持Discovered、Probing、Active、Stopped、Failed、Quarantined六种状态，并登记驱动类型、失败原因及最多6项BAR资源。

注册表拒绝重复驱动占用、BDF身份冲突、非法BAR范围、64位BAR高半部重复登记及不同活动设备之间的MMIO资源重叠。只有已确认停止或已安全失败的设备允许重新探测；Quarantined设备持续保留资源声明。

独立宿主单元测试DEVICE_REGISTRY_SELF_TEST_PASS已通过，AMD64内核完整编译及链接通过。当前注册表核心实现已完成，但尚未接管真实PCI枚举、BAR探测及驱动生命周期，因此不能宣称全系统设备资源保护已经生效。

下一轮依次接入统一PCI设备清单、VirtIO公共传输层及三个VirtIO设备驱动，再迁移E1000和SDHCI相关资源管理。完成真实设备组合运行验收前，Phase 2继续保持in_progress。

#### AMD64统一PCI Inventory及驱动绑定准备

AMD64 PCI类设备查询开始迁移为启动期一次性清单模式，覆盖256个PCI Bus及多功能设备。注册表容量为256项，超出容量或出现身份登记冲突时报告INVENTORY INCOMPLETE并停止使用不完整清单进行驱动发现。PCI配置访问仍使用CF8/CFC，尚未实现PCIe ECAM及多PCI Segment。

新增DeviceBinding所有权辅助类，提供显式begin、add_resource、activate、fail与stop接口，不允许通过析构函数自动释放仍可能被硬件访问的资源。该辅助类尚未接管实际驱动。

下一轮先接入VirtIO公共传输的设备所有权及BAR资源声明，再迁移VirtIO GPU、VirtIO-net和VirtIO-blk的成功、失败及设备停止路径；之后处理E1000。SDHCI当前仅执行只读硬件探测，不改变控制器状态，不能将其发现成功登记为完整驱动Active。Phase 2仍为in_progress。

AMD64统一PCI Inventory首次实际验收已通过：AMD64及i386编译成功，BIOS E1000、UEFI x64 VirtIO-net及无网卡Desktop/Headless运行测试8/8通过，全部要求PCI INVENTORY READY标记。统一设备发现清单已生效，实际驱动排他绑定及BAR资源声明仍待接入。

#### VirtIO设备排他绑定实施

AMD64的VirtIO GPU、VirtIO-net及VirtIO-blk已接入统一DeviceRegistry。公共VirtioPCI Transport在探测BAR之前获取设备独占Probing状态，并在映射资源之前登记实际BAR范围；PCI::memory_resource拒绝非Probing设备执行尺寸探测。驱动初始化完成后发布Active状态，确认复位及DMA释放成功后才允许解除绑定，无法确认安全停止时进入Quarantined状态。

AMD64及i386编译已通过。i386保留原有兼容路径，不启用AMD64设备注册表保护。新增组合专项测试用于验证多个VirtIO设备同时运行时具有独立设备ID、无BAR冲突及正常数据读写边界；实际磁盘后端仍为只读。

当前尚待实际组合运行结果确认，以及E1000资源登记迁移。SDHCI仍为只读探测路径。后续还需通过故障注入验证资源隔离路径，并进一步细化正常停止与运行失败的错误分类。Phase 2继续保持in_progress。

#### VirtIO多设备排他绑定实际验收完成（2026-12-23）

BIOS/UEFI x64 × Desktop/Headless × 宿主只读/可写RAW介质，共8/8组组合测试通过。Desktop同时运行VirtIO GPU、VirtIO-net和VirtIO-blk，Headless同时运行VirtIO-net和VirtIO-blk。全部设备具有独立DeviceId及正确Active驱动类型，未出现BAR资源声明冲突或设备绑定隔离异常。DHCP、GPU实际scanout、块设备确定性数据读取、160次重复请求及Ring3后台进程验收均通过。8组RAW镜像SHA256保持不变。

当前已验证VirtIO多设备共享平台基础设施及排他绑定的正常工作路径。异常复位及资源冲突故障注入仍待完成。下一步迁移E1000至统一DeviceRegistry，补齐非VirtIO网络设备的资源登记。

#### E1000统一设备绑定实际验收（2026-12-23）

E1000已接入DeviceRegistry及DeviceBinding，获取排他Probing状态后才允许BAR尺寸探测，登记完整BAR资源并验证实际寄存器窗口，初始化成功后发布Active状态。初始化失败时确认设备复位、PCI Bus Master停止及DMA资源回收，否则保留隔离状态。

AMD64及i386编译通过。BIOS/UEFI x64 Desktop/Headless普通运行回归8/8通过，E1000与VirtIO GPU组合回归4/4通过。本轮共12/12组运行场景通过，E1000专项要求真实Active绑定、DMA及DHCP成功标记。

至此四个主要PCI设备驱动已接入统一设备登记：E1000、VirtIO-net、VirtIO GPU、VirtIO-blk。SDHCI仍为只读探测，不宣称完整驱动绑定或存储功能。异常复位注入、动态卸载及热插拔尚未完成。

#### 下一实施单元：ACPI MADT与CPU/APIC拓扑

状态：in_progress。先建立经过校验的CPU、Local APIC、IOAPIC及ISA中断源覆盖信息，不写APIC寄存器，不改变PIC/PIT后端，不启动辅助CPU。拓扑发现与实际中断控制器切换必须分开验收。

#### MADT解析与CPU拓扑发现实施

MADT解析器宿主单元测试已通过，包含15组显式非法数据拒绝测试，以及有效Local APIC、x2APIC、IOAPIC、64位Local APIC地址覆盖和ISA中断路由解析测试。AMD64内核编译链接通过。

新增Platform::CpuTopology，使用CPUID探测启动CPU的APIC ID及APIC/x2APIC/MSR/TSC能力，结合经过checksum及固件内存边界验证的ACPI MADT建立CPU和中断控制器拓扑。明确区分固件发现CPU数、固件Enabled CPU数和实际运行CPU数。当前实际运行CPU数仍为1。

正式配置继续使用严格ACPI物理读取边界。已知SeaBIOS特殊保留内存布局仍需显式测试配置，禁止因MADT不可读而默认开放保留内存。APIC、IOAPIC、HPET、TSC时钟切换、辅助CPU启动及SMP调度尚未实施。真实固件多vCPU运行验收结果待记录，Phase 2仍为in_progress。

#### CPU/APIC拓扑实际发现验收完成（2026-12-23）

- AMD64及i386编译通过。
- UEFI x64真实MADT拓扑发现：1/2/4/8个vCPU × Desktop/Headless，共8/8通过。固件Enabled CPU数量与QEMU配置一致，BSP APIC ID匹配，IOAPIC及ISA中断覆盖信息成功解析。
- SeaBIOS默认严格ACPI读取策略：1/2/4/8个vCPU × Desktop/Headless，共8/8安全回退通过。未扩大保留物理内存读取范围。
- 全部16组场景保持PIC/PIT、单核运行、Ring3抢占及后台进程执行回收正常。
- 当前CPU拓扑发现已通过实际固件验收，但实际运行CPU始终为1，APIC控制器接管及SMP尚未实现。

下一步建设L1 Local APIC及IOAPIC硬件访问基础，首先使用只读寄存器探测校验实际控制器身份、版本及GSI范围。验证通过后再引入显式可选APIC中断后端，保留默认PIC/PIT路径。

#### APIC控制器访问基础实施

APIC GSI范围与路由解析宿主单元测试APIC_TOPOLOGY_SELF_TEST_PASS已通过，AMD64编译链接通过。

新增Platform::ApicProbe，依据经过验证的MADT及CPUID信息检查IA32_APIC_BASE MSR、BSP身份、Local APIC地址和当前xAPIC模式，并使用PMM保留范围与VMM Supervisor-only、Writable、UC映射检查保护设备寄存器访问。读取Local APIC ID/version及IOAPIC ID/version，根据硬件容量计算真实GSI范围，解析Timer、Keyboard及Mouse路由。

当前仅实施控制器发现，不启用Local APIC软件中断、不改写IOAPIC重定向表、不发送IPI、不启动辅助CPU。IOAPIC间接寄存器读取所需选择器写入会恢复原选择值。未知拓扑、非法映射、地址身份不一致或控制器范围冲突均拒绝接管。默认PIC/PIT继续工作。

待本轮真实QEMU验收确认控制器发现能力后，再建设显式可选APIC中断后端及安全切换流程。Phase 2仍为in_progress。

#### APIC控制器硬件发现实际验收完成（2026-12-23）

AMD64及i386编译通过。UEFI x64下1/2/4/8个vCPU × Desktop/Headless，共8/8组实际硬件控制器发现通过。验证Local APIC身份及版本、IOAPIC实际24个重定向引脚、IRQ0到GSI2、IRQ1到GSI1、IRQ12到GSI12映射。SeaBIOS严格ACPI回退8/8通过。全部16组场景维持PIC/PIT、单核Ring3抢占及后台进程回收正常。

当前具备经过真实QEMU验收的MADT解析、CPU/APIC拓扑、控制器寄存器访问及GSI路由计算基础，但尚未接管中断投递。

#### 下一实施单元：可选APIC/IOAPIC中断后端

状态：in_progress。新增显式启动选项yuanxiangos.irq=apic，默认继续使用PIC。首版仅支持已验证的xAPIC BSP及IOAPIC路由，继续使用PIT 100Hz作为时钟源，通过IOAPIC投递Timer、Keyboard及Mouse中断。保留现有IRQ逻辑编号、IDT Vector 32-47、Ring3抢占及syscall ABI。

切换前必须检查控制器身份、地址、GSI范围、IRQ路由冲突及Local APIC能力；准备独立Spurious Vector；屏蔽PIC和IOAPIC输入；保存必要控制器状态；设置Local APIC软件使能、TPR、LVT及固定投递路由；完成配置回读后才允许中断投递。不能确认安全恢复时禁止继续运行未知中断状态。SMP及Local APIC Timer不在本实施单元内。

IRQ启动模式解析器13项断言全部通过。IOAPIC重定向编码测试已通过。可选APIC后端继续分批实施：先建立控制器寄存器访问、状态保存及路由数据结构，再实现切换前验证、配置回读和失败隔离，最后接入IRQ分发及实际PIT投递验收。当前尚未改变正式中断投递路径，默认PIC/PIT保持不变。

#### 可选APIC中断后端首次实际运行验收

AMD64及i386完整构建通过，IRQ启动模式解析13项断言通过。UEFI x64 Headless首次真实APIC中断投递验收2/2通过，覆盖E1000及无网卡场景。测试强制检查APIC BACKEND ACTIVE、APIC PIT DELIVERY PASS，以及切换后的两个Ring3后台进程执行和回收。

当前已确认PIT通过IOAPIC向BSP实际投递中断，而非仅完成控制器发现。Desktop实际键鼠交互、VirtIO组合设备、SSH及默认PIC回归仍待完成。时钟源仍为PIT 100Hz，实际运行CPU仍为1。暂不将整个APIC实施单元标记为完成。

#### APIC运行路径扩展验收

UEFI x64实际APIC投递累计10/10组运行场景通过，包含Desktop、Headless、E1000、VirtIO-net、VirtIO GPU及无网卡组合，部分场景重复执行。SeaBIOS收到显式APIC请求时安全回退PIC，4/4组通过。当前已验证实际PIT投递和运行期Ring3后台任务，但真实PS/2键盘及鼠标中断仍需专项验收。

已在AMD64 IRQ分发入口增加一次性APIC键盘及完整鼠标包诊断标记，保持原有输入抢占及EOI顺序。下一步使用独立虚拟机进行真实Terminal交互，不影响用户现有虚拟机。

#### APIC实际输入交互验收通过

新增 tests/x86_64/test_apic_input_qemu.py，通过独立QEMU实例及QMP注入实际PS/2键盘、鼠标事件。UEFI x64 Desktop专项验收通过，耗时19.8秒。

已确认APIC IRQ1键盘中断、IRQ12完整鼠标包、Pacific桌面点击启动Ring3 Terminal、Shell输入及画面变化、Terminal退出、进程与内存资源回收。验收截图及串口日志保存在 build/runtime-acceptance/。

当前APIC后端已具备PIT及PS/2实际中断投递能力。下一步验证SSH网络服务、VirtIO块设备组合及默认PIC回归。当前仍为单核运行，尚未实现Local APIC Timer、SMP调度及IPI机制，不代表APIC相关架构全部完成。

#### APIC与E1000 SSH集成验收

UEFI x64 QEMU环境下，显式启用APIC的Desktop及Headless SSH集成测试2/2通过，总耗时150.0秒。测试强制确认APIC后端启用及实际PIT中断投递，并通过DHCP、SSH授权公钥认证、严格主机身份验证、非法密钥及用户拒绝、Shell命令、交互式PTY和会话恢复验收。

512MiB虚拟机环境下，Desktop已分配内存17708KiB，Headless已分配内存9608KiB，差值8100KiB，约7.91MiB。该数据为本次运行快照，不代表系统最低内存需求或长期内存稳定性。

E1000当前仍采用轮询网络处理机制，本次通过证明APIC中断后端与网络服务兼容，不代表E1000硬件中断驱动已经实现。

#### APIC与VirtIO-net SSH集成验收

UEFI x64 QEMU环境下，显式启用APIC的VirtIO-net SSH测试2/2通过，总耗时159.2秒，覆盖Desktop及Headless运行模式。

已验证实际APIC PIT中断投递、现代VirtIO-net PCI驱动、统一DMA与SplitQueue、DHCP、lwIP、Ring3 SSH服务、严格主机身份验证、授权公钥认证、非法密钥及用户拒绝、交互式PTY及会话恢复。测试确认未使用E1000回退驱动。

本次Desktop已分配内存17672KiB，Headless已分配内存9572KiB，差值8100KiB。结合此前E1000验收，APIC与两种网络驱动的SSH集成累计4/4通过。

当前网络驱动仍使用轮询机制，尚未实现MSI/MSI-X中断处理。不能将本次验收视为网络中断驱动、SMP或长期稳定性验收完成。

#### APIC与VirtIO多设备组合验收

UEFI x64 QEMU环境下，APIC与VirtIO-blk、VirtIO-net及Desktop模式下VirtIO GPU组合验收4/4通过，总耗时47.6秒。

覆盖Desktop及Headless运行模式、宿主只读及宿主可写介质。每组使用独立4MiB RAW磁盘，共8192个512字节扇区。全部通过首尾扇区及多扇区数据校验、越界及缓冲区保护、Guest只读策略、160次重复读取、独立设备绑定、实际APIC PIT中断投递及后台Ring3任务执行和回收。四组临时磁盘SHA256均保持不变。

至此，可选APIC后端已通过基础运行10组、SeaBIOS安全回退4组、实际键鼠及Terminal交互1组、E1000及VirtIO-net SSH集成4组、VirtIO多设备组合4组，累计23组运行验收通过，其中基础运行包含重复场景。

当前验收不代表VirtIO-blk写入、Flush、MSI/MSI-X、SMP、Local APIC Timer及真实硬件支持已经实现。下一步恢复默认PIC验收镜像，验证原有启动及设备运行路径未受到APIC接入影响。

#### 默认PIC完整兼容性回归及APIC实施单元结论

恢复未指定yuanxiangos.irq=apic的标准验收镜像后，QEMU默认PIC兼容性回归12/12通过：

| 固件 | Desktop有网卡/无网卡 | Headless有网卡/无网卡 | 耗时 |
|---|---|---|---|
| SeaBIOS | 2/2 | 2/2 | 39.2秒 |
| UEFI x64 | 2/2 | 2/2 | 43.2秒 |
| UEFI IA32 | 2/2 | 2/2 | 44.6秒 |

默认PIC回归总耗时127.0秒。所有场景均确认默认PIC选择、PIT时钟、后台Ring3任务执行及回收，以及对应的桌面和网络运行功能。

本轮APIC实施单元累计35组QEMU运行验收通过，包括19组实际APIC运行、4组显式请求APIC后的PIC安全回退、12组默认PIC兼容性回归。其中部分基础运行场景重复执行。AMD64与i386编译链接均已通过，但UEFI IA32引导AMD64内核不等同于i386内核运行验收。

实施状态：统一IRQ控制器及可选xAPIC/IOAPIC中断后端的QEMU功能验收完成。标准启动继续使用PIC；显式yuanxiangos.irq=apic且满足可信平台拓扑条件时启用APIC。尚未完成APIC真实硬件及VirtualBox专项验收、故障注入、x2APIC、MSI/MSI-X、Local APIC Timer、IPI及SMP调度。

Phase 2下一实施单元：平台时钟源与时钟事件进一步解耦，优先建立HPET发现、能力校验及只读探测，在保留现有PIT 100Hz调度时钟的前提下逐步建设独立单调时间源，避免同时改变中断控制器、调度器及时间语义。

### Phase 2：HPET平台时钟发现

已新增ACPI HPET描述解析器、模拟表自检及只读HpetProbe模块，AMD64完整编译链接通过。首次UEFI x64基础运行4/4通过，后续Headless诊断运行2/2通过，但原始HPET解析器拒绝了实际固件表，系统安全保留PIC/PIT运行路径。

实际固件诊断数据：表长度56字节，Block ID 0x8086a201，GAS System Memory地址空间0，寄存器宽度0，位偏移0，访问大小0，物理地址0xfed00000，序列编号0，Minimum Tick 0，Page Protection 0。

已定位拒绝原因为原解析器要求GAS宽度必须为64。针对实际观测到的固件编码进行最小兼容修改，仅额外接受宽度与访问大小同时为0的组合；HPET寄存器访问仍由固定硬件布局决定。新增实际固件表正向测试及5项不合法宽度/访问大小组合负向测试。原有ACPI校验和、地址空间、物理地址对齐、保留资源、Supervisor MMIO权限、缓存属性及硬件Block ID匹配检查保持不变。

当前兼容修改尚待重新构建和实际运行验收，不能标记HPET硬件发现成功。Minimum Tick为0不作为实际计数器频率，未来计时换算必须使用经过验证的硬件Period Femtoseconds字段。PIT 100Hz及原有时间接口继续保留。

#### HPET真实硬件只读发现通过

GAS宽度兼容修复后，UEFI x64 QEMU环境下Desktop及Headless、有网卡及无网卡共4/4组运行验收通过，耗时45.0秒。所有场景均通过HPET解析器自检、实际MMIO能力读取及READ ONLY DISCOVERY READY检查。

| 硬件属性 | 实际读取值 |
|---|---|
| MMIO基地址 | 0xfed00000 |
| Block ID | 0x8086a201 |
| 计数周期 | 10000000 fs，即10 ns |
| 标称计数频率 | 100 MHz |
| 主计数器宽度 | 64位 |
| 硬件定时器数量 | 3 |
| 主计数器启用状态 | 禁用 |
| Legacy Replacement状态 | 禁用 |
| 当前系统调度时钟 | PIT 100Hz |

至此，HPET ACPI发现、实际固件GAS兼容、物理资源与MMIO映射校验、硬件能力读取已在QEMU中得到验证。本阶段仅完成只读发现，尚未启动HPET主计数器，也未建立高精度单调时间源。

下一步增加HPET存在、设备缺失及ACPI不可用的自动化验收门控，随后实现可选HPET自由运行计数器。保留PIT作为ClockEvent及100Hz调度时钟，独立建立ClockSource接口，不修改现有用户态ticks ABI、网络超时和进程调度时间契约。

#### HPET只读发现正式验收结论

HPET专项自动化门控12/12通过，覆盖以下三种平台条件，每种条件均包含Desktop及Headless、有网卡及无网卡四组场景：

| 平台条件 | 验收结果 | 耗时 |
|---|---|---|
| UEFI x64，HPET显式启用 | 4/4 | 48.5秒 |
| UEFI x64，HPET显式禁用 | 4/4 | 52.8秒 |
| SeaBIOS，可信ACPI根表不可用 | 4/4 | 39.4秒 |

总耗时140.7秒。HPET存在时验证实际硬件能力；设备缺失或ACPI不可用时安全保留PIT。所有场景均通过原有系统运行及后台Ring3任务验收。

HPET只读发现实施单元完成QEMU功能验收。下一实施单元为独立ClockSource抽象及可选HPET自由运行计数器。默认继续使用PIT，不改变Clock::ticks、Clock::milliseconds32、Clock::milliseconds64及用户态时间ABI。

### Phase 2：独立ClockSource与ClockEvent解耦

新增ClockSource接口、HPET/PIT时间源后端、20项时间换算编译期断言及17项启动参数解析断言。AMD64完整编译、链接及Multiboot2格式验证通过。

支持yuanxiangos.clocksource=pit及yuanxiangos.clocksource=hpet，默认使用PIT。HPET后端只启用64位主计数器，不重置计数器，不修改比较器，不启用Legacy Replacement。保留PIT 100Hz作为ClockEvent及进程调度时钟，原有Clock接口和用户态ticks ABI保持不变。

首次HPET自由运行时间源专项验收4/4通过，耗时53.4秒，覆盖UEFI x64 Desktop及Headless、有E1000网卡及无网卡场景。所有场景均确认实际HPET计数增长、单调时间推进、亚10ms计时能力及独立PIT交叉验证通过。

当前已验证HPET作为独立时间源的基本功能，但尚未完成精确频率校准、长期漂移测试、运行期故障注入、SMP同步及真实硬件验收。新ClockSource尚未替换现有网络、GUI及进程调度时间接口。

#### ClockSource负向验收问题及修复

显式请求HPET且虚拟HPET设备禁用时，首个Desktop无网卡场景出现ClockSource交叉验证失败。日志确认HPET前置条件拒绝及PIT回退均正常，系统仍成功进入Desktop运行状态，两个Ring3后台任务执行及回收通过，但缺少MONOTONIC PROGRESS PASS和PIT TIME CONTRACT PASS，因此本轮专项验收未通过。

源码审查发现原交叉验证分别读取PIT ticks与纳秒时间，存在PIT中断恰好发生在两次读取之间的采样竞争窗口。本次将初始及循环采样改为短暂中断保护下的一致性快照，采样之间恢复中断，保留PIT正常投递。同时增加实际ticks、纳秒增量、参考纳秒值、采样顺序及亚tick推进诊断。

不放宽PIT纳秒增量必须严格等于ticks增量乘以10000000的验收条件，不降低HPET交叉验证要求。该修复及采样竞争假设仍需重新构建和实际运行确认。

一致性快照修复后，HPET设备缺失专项验收4/4通过，耗时47.6秒。Desktop及Headless、有网卡及无网卡场景均通过HPET前置条件拒绝、PIT安全回退、单调时间推进及严格PIT时间契约检查。原有验收标准未降低。下一步重新验证HPET实际运行路径，排除采样修复引入的回归。

#### ClockSource一致性快照修复后的定量验收

修复后HPET设备缺失回退4/4通过，耗时47.6秒；实际HPET运行回归4/4通过，耗时43.2秒。全部8组采样顺序有效。

| 场景 | PIT参考ticks | PIT参考时间(ns) | HPET实测增量(ns) | PIT回退增量(ns) |
|---|---:|---:|---:|---:|
| Desktop有网卡 | 10 | 100000000 | 90905000 | 100000000 |
| Desktop无网卡 | 10 | 100000000 | 95027000 | 100000000 |
| Headless有网卡 | 10 | 100000000 | 94932500 | 100000000 |
| Headless无网卡 | 10 | 100000000 | 93397500 | 100000000 |

四组PIT回退场景均严格满足100Hz时间契约，未观察到亚tick推进。四组HPET场景均观察到独立亚tick推进，实际时间增量范围90.905至95.027ms，符合当前启动阶段交叉验证条件。

注意：PIT参考值为10个离散中断计数对应的标称100ms，采样起点不一定与PIT中断边界对齐，因此上述差值不能直接解释为HPET频率误差或长期时钟漂移。本次证明独立时间源基本功能及采样一致性修复有效，不代表精确时钟校准完成。

下一步继续可信ACPI不可用时的ClockSource回退验收，以及APIC与HPET独立时间源组合运行测试。

#### ClockSource前置条件回退验收

SeaBIOS可信ACPI根表不可用时，显式请求HPET的ClockSource回退测试4/4通过，耗时37.0秒。所有场景均确认HPET前置条件拒绝、PIT后端选择、单调时间推进及严格PIT时间契约通过。

一致性快照修复后的ClockSource专项验收累计12/12通过，总耗时127.8秒，包括UEFI x64实际HPET运行4组、HPET设备禁用回退4组、SeaBIOS可信ACPI不可用回退4组。

下一步进行xAPIC/IOAPIC中断控制器、PIT 100Hz ClockEvent及HPET ClockSource组合验收，验证三个平台组件之间的解耦关系。当前仍为单BSP运行，未实现Local APIC Timer、SMP及动态时钟事件切换。

#### APIC、ClockEvent及ClockSource组合验收

UEFI x64 QEMU环境下，显式启用yuanxiangos.irq=apic和yuanxiangos.clocksource=hpet的组合验收4/4通过，耗时43.7秒，覆盖Desktop及Headless、有E1000网卡及无网卡场景。

已验证三个独立平台组件协同运行：

- Interrupt Controller：xAPIC及IOAPIC负责中断路由和实际投递。
- ClockEvent：PIT 100Hz继续提供周期性中断及进程抢占调度。
- ClockSource：HPET 64位自由运行计数器提供独立单调时间，亚tick推进及PIT交叉验证通过。

所有场景均通过后台Ring3任务执行及回收验收。HPET Legacy Replacement保持禁用，原有用户态时间ABI不变。

下一步验证HPET缺失时仅ClockSource回退PIT，而APIC中断控制器保持正常工作，以进一步证明平台组件之间的独立性。当前尚未实现Local APIC Timer、Tickless调度、SMP及动态ClockEvent切换。

#### 平台组件独立回退验收

UEFI x64环境下，同时请求APIC及HPET，但通过pc,hpet=off禁用HPET设备，四组Desktop及Headless运行测试4/4通过，耗时44.8秒。

全部场景均确认APIC中断控制器保持启用、PIT通过IOAPIC实际投递中断、HPET ClockSource因设备缺失安全回退PIT、单调时间推进及严格PIT时间契约通过。后台Ring3任务、桌面及网络功能正常。

该结果证明ClockSource的前置条件失败不会迫使Interrupt Controller同时回退，两个组件具备独立选择及初始化回退能力。当前组合验收累计8/8通过，运行期故障注入仍待完成。

#### APIC与HPET双重安全回退验收

SeaBIOS环境下同时显式请求APIC及HPET，由于可信ACPI根表不可用，两个平台组件分别拒绝初始化并安全保留PIC及PIT。Desktop及Headless、有网卡及无网卡共4/4组验收通过，耗时34.0秒。

APIC、ClockEvent及ClockSource组合专项验收累计12/12通过，总耗时122.5秒：实际APIC与HPET组合4组、HPET缺失但APIC保持工作4组、SeaBIOS双重回退4组。

已验证平台组件具有独立初始化、选择及前置条件失败回退能力。下一步扩展VirtIO设备组合运行，验证统一PCI、DMA、SplitQueue、网络及图形驱动与新平台时钟架构的兼容性。运行期故障注入、精确频率校准及长期稳定性仍待验收。

#### APIC、HPET及VirtIO图形网络组合验收

UEFI x64 Desktop环境下，APIC中断控制器、PIT 100Hz ClockEvent、HPET ClockSource与VirtIO GPU及VirtIO-net组合验收2/2通过，耗时22.7秒。

已验证实际VirtIO GPU scanout、VirtIO-net驱动绑定及DHCP、统一PCI设备注册、DMA与SplitQueue、APIC中断投递、HPET亚tick时间推进、PIT交叉验证以及Ring3后台任务执行和回收。

本轮平台组件组合验收累计14/14通过，总耗时145.2秒。现有网络与图形驱动仍采用轮询机制，尚未实现MSI/MSI-X。

下一步验证非法及冲突ClockSource启动参数，确保参数解析失败不会意外启用HPET或破坏默认PIT时间契约。

#### ClockSource非法启动参数验收

UEFI x64环境下，HPET设备真实存在且只读发现成功，但启动参数yuanxiangos.clocksource=invalid被明确拒绝。Desktop及Headless、有网卡及无网卡共4/4组验收通过，耗时43.7秒。

所有场景均保留默认PIC、PIT ClockSource及PIT 100Hz ClockEvent，通过单调时间推进、严格PIT时间契约及后台Ring3任务执行和回收检查。未出现HPET时间源实际启用标记。

下一步验证同时指定HPET和PIT的冲突启动参数，确保不会因参数顺序产生非预期硬件启用行为。

#### ClockSource冲突启动参数验收

同时指定yuanxiangos.clocksource=hpet和yuanxiangos.clocksource=pit时，UEFI x64 Desktop及Headless、有网卡及无网卡共4/4组验收通过，耗时51.6秒。即使HPET硬件存在，冲突配置仍被明确拒绝，系统保留默认PIC及PIT时间源，严格时间契约及后台Ring3任务验收通过。

非法及冲突启动参数专项验收累计8/8通过，总耗时95.3秒。

截至本实施节点，ClockSource一致性快照修复后的独立时间源验收12/12、平台组件组合验收14/14、非法及冲突参数验收8/8，累计34组运行场景通过。

下一步恢复默认启动参数，执行SeaBIOS、UEFI x64及UEFI IA32兼容性回归，随后实施运行期故障注入，验证HPET计数器停止、异常倒退及配置变化时的连续时间回退机制。当前运行期故障检测已经实现，但尚未完成专项故障注入验收。

#### ClockSource默认启动完整兼容性回归

恢复无显式APIC及ClockSource参数的默认验收镜像后，全部12组QEMU运行回归通过：

| 固件 | Desktop | Headless | 耗时 |
|---|---|---|---|
| SeaBIOS | 2/2 | 2/2 | 33.6秒 |
| UEFI x64 | 2/2 | 2/2 | 44.1秒 |
| UEFI IA32 | 2/2 | 2/2 | 44.9秒 |

总耗时122.6秒。所有场景均确认默认PIC、PIT ClockSource及PIT 100Hz ClockEvent正常工作，严格时间契约及Ring3后台任务执行和回收通过。UEFI环境下即使HPET硬件存在，默认启动也未选择HPET时间源。

ClockSource一致性快照修复后的独立时间源验收12组、平台组件组合验收14组、非法及冲突参数验收8组、默认兼容性回归12组，累计46组通过。

UEFI IA32引导AMD64内核不代表i386内核运行验收完成。当前继续保持Phase 2实施状态，下一实施单元为ClockSource运行期故障注入与连续时间回退验证。长期时钟漂移、SMP同步及真实硬件验收仍未完成。

故障注入设计要求：仅允许在独立测试构建中启用，正式内核不得包含可触发的故障注入入口。首先验证计数器停滞、计数器倒退及配置异常三种故障检测路径，再验证PIT回退时纳秒时间不倒退、回退后持续推进及原有调度功能不受影响。区分模拟读取故障与真实硬件故障，不将模拟验证描述为物理硬件故障验收。

#### ClockSource运行期故障注入：计数器停滞

新增独立CLOCK_SOURCE_FAULT_FIXTURE测试构建，故障内核存放于build/clock-fault/x86_64，专项验收镜像及日志存放于build/runtime-acceptance/clock-fault-stall。首次完整故障内核构建及镜像打包成功，耗时233.2秒。

UEFI x64环境下，模拟HPET计数器停滞专项验收4/4通过，耗时45.6秒，覆盖Desktop及Headless、有E1000网卡及无网卡场景。

全部场景均确认真实HPET初始化及PIT交叉验证通过后，进入Runtime并注入模拟计数器停滞。经过至少10个独立PIT ticks检测故障，自动回退PIT时间源，回退瞬间纳秒时间保持连续，随后至少20个PIT ticks严格满足每tick推进10000000ns的时间契约。故障事件顺序及唯一性检查、后台Ring3任务执行及回收均通过。

本次验证的是读取侧模拟故障及实际软件恢复路径，不代表真实物理HPET硬件故障验收。接下来继续计数器倒退及配置异常专项测试，并验证正式内核不包含故障注入入口。

#### ClockSource运行期故障注入：计数器异常倒退

UEFI x64 QEMU环境下，模拟HPET计数器异常倒退专项验收4/4通过，耗时44.9秒，覆盖Desktop及Headless、有E1000网卡及无网卡场景。

全部场景均确认真实HPET初始化成功后注入计数器倒退1个计数单位的读取侧故障，运行期检测正确识别异常倒退，未将其误判为正常64位计数器回绕。系统在当前采样立即回退PIT，纳秒时间保持连续且未饱和至UINT64_MAX，随后至少20个PIT ticks严格满足时间推进契约。

计数器停滞及异常倒退专项验收累计8/8通过，总运行耗时90.5秒。下一步验证HPET配置异常检测及恢复机制。上述结果属于模拟读取侧故障验收，不代表真实物理硬件故障验收。

#### ClockSource运行期故障注入完整验收

HPET配置异常专项验收4/4通过，耗时50.2秒。全部场景均确认模拟General Configuration寄存器读取异常后立即停止依赖HPET时间源，安全回退PIT，纳秒时间保持连续，随后至少20个PIT ticks严格满足时间推进契约。

三种运行期读取侧故障注入专项验收全部通过：

| 故障类型 | Desktop | Headless | 耗时 |
|---|---|---|---|
| 计数器停滞 Stall | 2/2 | 2/2 | 45.6秒 |
| 计数器倒退 Regression | 2/2 | 2/2 | 44.9秒 |
| 配置异常 Configuration | 2/2 | 2/2 | 50.2秒 |

累计12/12通过，总运行耗时140.7秒。全部场景均验证真实HPET初始化、运行期指定故障检测、时间连续回退、PIT持续推进、故障事件顺序及唯一性，以及后台Ring3任务执行和回收。

ClockSource一致性快照修复后的功能、组合、参数拒绝、默认兼容性及运行期故障注入验收累计58组通过。此前失败记录仍保留，不计入通过数量。

故障注入仅模拟寄存器读取结果，不代表真实物理硬件故障验收。下一步验证正式内核构建隔离，确认故障注入入口及相关启动参数处理代码未进入正式内核，再执行正常运行回归。Phase 2仍处于实施阶段。

#### ClockSource故障注入构建隔离验收

正常AMD64内核及默认验收镜像重新构建成功，耗时117.6秒。随后执行正式内核与故障测试内核的ELF符号、二进制字符串及编译配置隔离检查，全部通过，耗时2.4秒。

- 正式内核：build/x86_64/kernel.bin，492192字节，不包含fault_test_poll符号、CLOCK-FAULT诊断标记及三种yuanxiangos.clockfault触发参数字符串。
- 专用测试内核：build/clock-fault/x86_64/kernel.bin，493096字节，包含完整故障注入入口及三种触发参数。
- 两种构建的.build-config记录相互隔离，YUANXIANGOS_CLOCK_SOURCE_FAULT_FIXTURE宏仅存在于专用测试构建。
- 专用测试内核文件比正式内核增加904字节，该差值为ELF文件大小差异，不代表实际运行内存开销。

故障注入专项运行验收12/12及构建隔离检查均已通过。下一步验证最新正式内核默认运行路径，随后检查i386构建兼容性及Phase 2剩余实施项目。

#### ClockSource正式内核最终正常运行回归

重新构建的非故障注入AMD64内核在UEFI x64环境下，Desktop及Headless、有网卡及无网卡共4/4组运行回归通过，耗时45.3秒。

确认正式构建不存在故障注入入口，默认PIC、PIT ClockSource及PIT 100Hz ClockEvent正常工作，HPET只读发现、严格时间契约、单调时间推进及后台Ring3任务执行和回收全部通过。

ClockSource一致性快照修复后的功能、组合、参数拒绝、默认兼容性、运行期故障注入及最新正式内核运行回归累计62组通过，其中部分场景重复执行。独立ClockSource实施单元的当前QEMU功能及模拟故障验收完成。

仍待完成长期时钟漂移测试、真实硬件验收、SMP同步及ClockSource调用方迁移。Phase 2平台抽象整体保持实施状态，下一步检查i386构建兼容性，并进入独立ClockEvent后端及Local APIC Timer能力建设。

#### i386构建兼容性确认

完成AMD64 HPET、独立ClockSource及运行期故障注入实施后，i386独立完整构建通过，耗时5.9秒。成功生成build/boot.bin、build/kernel.bin及build/os-image.bin，内核及磁盘镜像显示大小约258KiB。

新增AMD64平台时钟模块及专用故障注入构建未破坏原有i386编译链接路径。此次仅完成构建兼容性验证，不代表i386实际运行验收完成。

### Phase 2：独立ClockEvent及Local APIC Timer

下一实施单元目标是将周期性调度事件的硬件实现进一步独立于ClockSource和Interrupt Controller。初始阶段保持PIT 100Hz默认行为及现有用户态ticks ABI，逐步建设Local APIC Timer能力探测、寄存器所有权管理、计数频率校准、专用中断向量及可选周期事件后端。

实施顺序：先审查现有PIT及IRQ分发机制，再建立ClockEvent接口；随后实现Local APIC Timer只读能力检查、屏蔽状态下的计数校准及恢复机制；最后实现显式启动参数选择、实际定时器中断投递和安全回退验收。暂不同时引入SMP、Tickless调度或新的进程调度策略。

#### Local APIC Timer首次只读探测结果

ClockEvent接口重构及Local APIC Timer只读探测接入后，UEFI x64 Headless有网卡及无网卡基础回归2/2通过，耗时23.0秒。APIC中断投递、HPET ClockSource及PIT ClockEvent均正常。

实际Local APIC Timer寄存器状态如下：

| 寄存器 | 无网卡 | 有网卡 |
|---|---|---|
| LVT Timer (0x320) | 0x00030020 | 0x00030020 |
| Divide Configuration (0x3e0) | 0x0000000b | 0x0000000b |
| Initial Count (0x380) | 0x00989680 | 0x00989680 |
| Current Count (0x390) | 0x000e0010 | 0x00474feb |

LVT为屏蔽状态、周期模式、向量0x20；分频器为1，初始计数为10000000。两个场景的当前计数均非零。这表明现有Local APIC Timer仍保留此前的周期计数配置，虽然中断已被屏蔽，但硬件计数器没有停止。

现有ApicTimer安全检查正确拒绝接管，继续保留PIT ClockEvent。本轮不计为Local APIC Timer发现成功或校准成功。

根因分析：现有ApicIrq在接管中断控制器时屏蔽所有LVT，但没有停止Local APIC Timer。后续必须建立独立且显式的定时器所有权移交过程，而不是直接放宽停止状态检查。仅在指定Local APIC Timer实施请求、确认APIC已经接管、PIT稳定运行、LVT已屏蔽且无相关待处理中断后，才允许停止遗留计数器。默认启动路径仍保留现状。对于正在运行的遗留计数器，不承诺能够无损恢复其原始相位。

### Phase 2：Local APIC Timer 校准阶段验收（2026-12-23）

已实现显式 LAPIC Timer 所有权获取、受限寄存器操作及 HPET 参考时钟校准。使用 `yuanxiangos.irq=apic yuanxiangos.clocksource=hpet yuanxiangos.clockevent=calibrate` 启用。校准期间保持 LAPIC LVT 屏蔽、单次计数模式、16 分频及 PIT IRQ0 持续工作。采样窗口为 100–200ms，具有有限轮询次数、计数器单调性检查、HPET 后端检查和独立 PIT tick 进度检查。校准结束后必须验证 LAPIC 计数器安全停止。

QEMU UEFI x64 实际验收：4/4 通过。

| 场景 | HPET 时间(ns) | LAPIC下降计数 | 100Hz初始计数 |
|---|---:|---:|---:|
| Desktop 无网 | 100000200 | 6249013 | 624900 |
| Desktop E1000 | 100001300 | 6249281 | 624920 |
| Headless 无网 | 100000000 | 6249094 | 624909 |
| Headless E1000 | 100003000 | 6249231 | 624904 |

四组均通过后台进程执行及回收、PIT 调度、HPET 单调时钟和安全停止检查；有网场景通过默认未授权 SSH 禁止监听检查。测试同时验证周期计数计算与事件顺序。AMD64 编译及 Multiboot2 检查通过。

当前限制：上述校准结果仅证明 QEMU 虚拟硬件上的实际计数器测量有效，不代表真实硬件精度。ClockEvent 仍由 PIT 提供 100Hz 调度事件，LAPIC 周期中断、向量 0x40 的调度处理及事件源安全切换尚未启用。下一阶段先独立验证 LAPIC 周期中断及 EOI，再执行单一调度事件源切换，保留 PIT 回退机制。默认启动配置保持不变。

补充验收：VirtIO-net 组合测试 4/4、VirtIO GPU 与 VirtIO-net 组合测试 2/2 均通过。累计执行 10 次校准验收，全部通过（包含重复无网基线）。全部测得的 100Hz 周期初始计数范围为 624881–624920。LAPIC 此时仍未承担调度任务。

#### LAPIC 周期中断初次验收问题

首次 Desktop 无网周期探针实际收到 LAPIC 26 次、PIT 27 次、调度 tick 27 次。中断入口、连续 EOI 及单一调度事件计数已有实际证据，但 LAPIC 未满足约300ms内30±3次事件的绝对频率门控，因此本次验收失败。系统安全停止 LAPIC 探针并继续使用 PIT，Desktop 和后台进程执行回收正常。历史 HPET/PIT 交叉检查中，10个PIT tick 对应的HPET时间约121.8–165.7ms，表明已有虚拟时钟与中断交付偏差；具体原因仍待验证。下一步减少测量循环中频繁关闭中断的操作，保持原频率阈值不变，重新测试。未通过前不执行调度事件源切换。

#### LAPIC 周期中断独立探针复验

降低中断关闭采样频率，在采样之间增加256次可中断的 PAUSE 循环，保持原频率验收阈值不变。QEMU UEFI x64 复验4/4通过。

| 场景 | HPET测量时间(ns) | LAPIC事件 | PIT事件 | 调度tick | 校准初始计数 |
|---|---:|---:|---:|---:|---:|
| Desktop 无网 | 300006400 | 29 | 30 | 30 | 624942 |
| Desktop E1000 | 300014700 | 29 | 30 | 30 | 624935 |
| Headless 无网 | 300423900 | 29 | 30 | 30 | 624953 |
| Headless E1000 | 300003800 | 29 | 30 | 30 | 624952 |

四组均通过真实周期中断、连续EOI、安全停止、单一调度事件源及后台进程执行回收检查。LAPIC事件未增加调度tick，PIT仍是唯一调度源。下一步实施显式LAPIC调度源切换，保留PIT作为独立监测及启动失败回退路径。

#### LAPIC 调度源切换首次验收

首次显式 `yuanxiangos.clockevent=lapic` 启动未进入实际调度源切换阶段。前置周期探针只收到20次LAPIC事件、18次PIT事件和18次调度tick，未满足绝对频率门控。HPET校准成功，PIT与调度tick保持一致，系统安全保留PIT并完成Desktop及后台进程验收。QEMU stderr为空。由于两种中断源均出现交付不足，暂不能归因于LAPIC硬件配置错误。进一步减少采样临界区频率，将可中断PAUSE间隔从256次增加至4096次，轮询上限同比缩小16倍，保留原测量窗口和频率门控。此调整尚待复验，不代表问题已经解决。

#### LAPIC 调度源切换：确定性虚拟时间验收

普通QEMU复验仍存在中断交付不足：LAPIC、PIT及调度tick均为22次，前置频率门控拒绝切换，系统安全保留PIT。

采用独立QEMU TCG诊断配置 `-accel tcg,thread=single -icount shift=3,align=off,sleep=off`，保持原频率门控不变，UEFI x64 实际切换验收4/4通过。

| 场景 | 独立探针时间(ns) | 切换验证时间(ns) | 切换后LAPIC/PIT/调度tick |
|---|---:|---:|---:|
| Desktop 无网 | 300039990 | 300012390 | 30/30/30 |
| Desktop E1000 | 300039990 | 300012390 | 30/30/30 |
| Headless 无网 | 300040000 | 300012380 | 30/30/30 |
| Headless E1000 | 300040000 | 300012380 | 30/30/30 |

四组校准时间均为100000780ns，下降计数6250049，100Hz初始计数625000。切换前由PIT独占调度tick，切换后由LAPIC独占调度tick。PIT保留独立IRQ路径，后台进程执行回收正常，有网场景DHCP及未授权SSH禁止监听检查通过。

确定性测试支持虚拟时间及宿主调度因素影响普通QEMU中断交付的判断，但尚未完全确定根因。当前不能宣称普通QEMU频率验收或真实硬件验收完成。运行时LAPIC失速回退代码已编译，尚需故障注入验证。默认PIC/PIT启动策略保持不变。

#### LAPIC运行时失速与PIT watchdog恢复验收

独立故障注入内核使用 `CLOCK_EVENT_FAULT_FIXTURE=1`，输出限定为 `build/clock-event-fault/x86_64`，测试镜像位于 `build/runtime-acceptance/clock-event-fault`。故障注入代码不应进入生产内核。

QEMU UEFI x64、TCG确定性虚拟时间环境，实际故障注入验收4/4通过。测试先使用LAPIC抢占永不主动让出CPU的Ring 3进程，随后停止LAPIC硬件计数器，保留其调度所有权，由PIT watchdog检测连续10次PIT事件无LAPIC进展并恢复PIT调度。

| 场景 | 故障后PIT事件 | LAPIC事件 | 恢复后的调度tick |
|---|---:|---:|---:|
| Desktop 无网 | 11 | 0 | 1 |
| Desktop E1000 | 11 | 0 | 1 |
| Headless 无网 | 15 | 0 | 5 |
| Headless E1000 | 15 | 0 | 5 |

四组均验证了LAPIC实际Ring 3抢占、PIT自动恢复抢占、HPET单调时间未倒退、测试进程资源回收及后续后台进程执行回收。Desktop采用1 tick交互时间片，Headless采用5 tick默认时间片，故障恢复后的实测结果符合现有调度配置。

限制：失速期间未补偿丢失的调度tick；watchdog依赖PIT IRQ持续可用，不能恢复整个中断控制器失效。当前保留双定时器，因此尚未实现tickless或低功耗定时器关闭。普通QEMU的绝对频率门控仍需单独验收，真实硬件尚未测试。

#### LAPIC跨固件与VirtIO组合补充验收

最新正常内核通过故障注入构建隔离检查。QEMU确定性虚拟时间补充验收10/10通过：UEFI x64与VirtIO-net组合4/4、UEFI IA32引导AMD64内核4/4、VirtIO GPU与VirtIO-net组合2/2。包含重复无网基线。全部场景的校准初始计数均为625000，独立周期探针及调度源切换验证均收到30次LAPIC事件、30次PIT事件和30次调度tick。未发生意外watchdog回退，后台进程执行回收正常。

累计确定性LAPIC正常切换测试14次、故障注入测试4次，均通过。下一步验证授权SSH Exec/PTY、实际PS/2输入和VirtIO-blk组合运行，再执行默认PIC/PIT及安全回退回归。普通QEMU绝对频率兼容性和真实硬件验收仍未完成。

#### LAPIC授权SSH专项验收

QEMU UEFI x64确定性虚拟时间、E1000网络环境，Desktop与Headless授权SSH专项测试2/2通过。包括DHCP、严格主机身份验证、Ed25519公钥认证、version/netstat/ps/free/ls命令、交互PTY、共享ShellSession、错误密钥及错误用户名拒绝、连接恢复。整个测试期间未发生LAPIC watchdog意外回退、HPET运行时故障或CPU异常。使用临时测试身份及独立私有镜像，不修改个人部署配置。

VirtIO-net环境下的授权SSH专项补充验收2/2通过。累计LAPIC调度环境下E1000及VirtIO-net授权SSH测试4/4通过，覆盖Desktop与Headless、Exec、PTY、认证拒绝和会话恢复。测试采用QEMU确定性虚拟时间。

#### LAPIC与VirtIO块设备联合验收

QEMU UEFI x64确定性虚拟时间环境，VirtIO-blk联合验收4/4通过，覆盖Desktop与Headless、宿主只读与可写介质、VirtIO-net及Desktop VirtIO GPU。验证首尾扇区、多扇区读取、越界及缓冲区保护、160次重复请求、统一设备资源绑定及后台进程执行回收。全部4MiB RAW测试磁盘SHA256保持不变，LAPIC调度持续有效，未发生意外PIT回退。当前仍为Guest只读块设备实现，磁盘写入、Flush及持久化文件系统留待Phase 4实施。

#### LAPIC与Pacific交互专项验收

QEMU UEFI x64、TCG icount时间对齐模式下，实际PS/2鼠标和键盘中断交付、Pacific Terminal启动、Shell命令输入、画面变化、应用退出及进程资源回收验收通过。整个交互过程保持LAPIC调度，未发生意外PIT回退。此测试不代表连续窗口拖动性能、真实硬件输入延迟或GPU加速性能已完成验收。

### Phase 2：ClockSource调用方迁移及默认路径回归

新增 `kernel/platform/monotonic_deadline.h`，提供独立于调度时间片的单调毫秒超时接口，包含32位回绕、超时边界及零时长编译期断言。AMD64使用ClockSource，i386保留原PIT计时路径。

已迁移调用方：
- lwIP `sys_now()`：使用单调毫秒时间，保留32位返回值及回绕语义。
- VirtIO-net TX：保留500ms超时及2000万次轮询上限。
- VirtIO GPU命令提交：保留500ms超时及2000万次轮询上限。
- VirtIO-blk请求：保留1000ms超时及4000万次轮询上限。
- SDHCI MMIO时间适配：保留CommandIO的10ms计时单位、有限轮询及保守硬件延时策略。

启动早期尚未配置ClockSource时继续使用原Clock tick时间基准。PIC/APIC切换后建立独立PIT参考时间epoch。进程时间片、CPU tick统计及现有用户Syscall ABI保持不变。

最新默认PIC/PIT运行时回归12/12通过：BIOS 4/4、UEFI x64 4/4、UEFI IA32引导AMD64内核4/4，均覆盖Desktop、Headless、有网与无网。独立AMD64内核探针链接依赖已修复并实际运行通过，i386构建通过。正常内核故障注入代码隔离检查通过。

当前尚需对迁移后的HPET/LAPIC、授权SSH及VirtIO设备组合执行最终专项回归；SDHCI真实硬件尚未验收。Phase 2仍处于实施阶段。

#### ClockSource调用方迁移后专项回归

最新AMD64内核在QEMU UEFI x64确定性虚拟时间环境下通过以下回归：LAPIC/HPET运行时4/4、VirtIO-net授权SSH Exec及PTY 2/2、VirtIO-blk/net/GPU联合运行4/4。全部通过，共10次专项验收。四组LAPIC切换验证均收到30次LAPIC事件、30次PIT事件和30次调度tick，校准初始计数均为625000。四组块设备测试均通过数据验证、越界拒绝及RAW磁盘SHA256完整性检查。未发现单调时间接口迁移导致的网络、调度或设备运行回归。

#### HPET失速与LAPIC调度并存验收

将ClockSource故障注入测试的时间基准由调度tick改为独立PIT参考计数，保持生产环境故障检测阈值不变。QEMU UEFI x64确定性虚拟时间环境下，Desktop和Headless分别在有网、无网模式下完成HPET失速回退测试，4/4通过。HPET失速后的单调时间回退、PIT参考计数及LAPIC调度相关断言全部通过。

完成剩余Clock::ticks调用点审查。当前调用主要用于GUI帧统计、进程调度、既有Syscall ABI、APIC初始化及定时器校准测试。暂不将这些调用机械替换为ClockSource，以避免改变现有调度及应用接口语义。

#### HPET运行期故障完整矩阵验收

HPET失速、计数倒退及配置异常三类故障，在LAPIC ClockEvent与独立PIT参考时间同时存在的环境下，各完成Desktop/Headless、有网/无网四组测试，累计12/12通过。单调时间保护与PIT回退相关断言均通过，未降低原有验收阈值。

下一实施单元为设备生命周期及DMA故障隔离。当前DeviceRegistry已经具备Discovered、Probing、Active、Stopped、Failed、Quarantined状态，但真实设备异常复位注入、运行期停止及重新绑定尚需验证。Phase 2继续保持in_progress，不将设备登记等同于完整热插拔能力。

### Phase 2：设备生命周期与故障隔离实施单元

源码审查发现三个VirtIO驱动已经具备复位、PCI Bus Master关闭、DMA释放及隔离基础，但仍存在以下待解决问题：

1. VirtIO PCI Transport的reset使用固定100万次轮询，尚未建立统一单调时间超时及复位故障注入机制。
2. VirtIO-blk的registered_id阻止已经注册的设备重新初始化；块设备注册表尚无显式离线、解绑及重新绑定契约。
3. VirtIO-net的正常shutdown与异常shutdown均将设备登记为Failed，需要区分主动停止与运行失败，同时保留RX回调期间延迟回收机制。
4. VirtIO GPU运行期present失败沿用初始化失败处理；初始化阶段编号不能准确表达运行期故障原因。
5. 设备状态异常时应停止新请求，先确认设备复位及PCI Bus Master关闭，再释放DMA；无法确认时必须保留DMA及BAR资源所有权，禁止重新绑定。

实施顺序：先统一VirtIO复位及错误分类，再以只读VirtIO-blk作为生命周期验收入口，验证真实QEMU设备正常停止、复位确认、DMA释放、稳定设备ID及重新绑定。随后增加独立测试构建中的复位确认失败注入，验证Quarantined状态、DMA保留及禁止重新绑定。故障注入不得进入正常生产构建，不访问宿主机真实磁盘。完成块设备验收后，再扩展至网络和显示后端。物理热插拔、动态BAR迁移及IOMMU隔离不得在缺少对应实现与验收时声明完成。

#### VirtIO-blk正常停止及重新绑定验收

BlockDevice新增显式detach/reattach接口，保留原有逻辑设备ID，验证后端所有者、几何参数及访问策略一致性，拒绝忙状态和未就绪后端。离线设备不再执行后端读写或Flush操作。独立C++单元测试通过。

VirtIO-blk新增stop接口，在停止新请求后确认设备复位及PCI Bus Master关闭，释放DMA资源并将DeviceRegistry状态更新为Stopped。重新初始化仅接受原PCI设备身份及原逻辑块设备几何参数，不重新分配逻辑设备ID，不改变Guest只读策略。

QEMU UEFI x64、APIC/HPET/LAPIC确定性时间环境下，Desktop及Headless分别搭配宿主只读和可写RAW媒体，四组联合设备测试全部通过。每组执行三次停止及重新绑定，累计12次生命周期循环通过。逻辑块设备ID、PCI设备ID、BAR资源、DMA物理页计数恢复、磁盘数据及完整RAW SHA256均通过断言。此前因编辑工具删除注册代码导致的运行失败已修复，并重新完成全部实际运行验收。

当前验证的是同一QEMU PCI设备的逻辑停止及重新绑定，并非物理热插拔或媒体身份验证。下一步实施隔离构建中的复位确认失败注入，验证DMA保留、Quarantined状态和禁止重新绑定。

#### VirtIO-blk复位确认失败与DMA隔离验收

新增独立VIRTIO_RESET_FAULT_FIXTURE构建配置，仅允许输出至build/virtio-reset-fault/x86_64。镜像构建入口新增--virtio-reset-fault，QEMU验收入口新增--reset-fault。正式AMD64内核故障注入标记隔离检查通过。

故障测试首先实际执行设备复位及PCI Bus Master关闭，随后模拟复位确认丢失，不故意维持危险DMA活动。Desktop/Headless、宿主只读/可写RAW媒体共四组测试全部通过。已验证DeviceRegistry进入Quarantined及ResetUnconfirmed状态、BAR资源所有权保留、DMA物理页不释放、逻辑块设备离线、读取目标缓冲区不被修改、连续三次重新初始化及停止请求均被拒绝。其余运行时及设备组合相关断言通过，四组临时RAW磁盘SHA256均保持不变。

至此VirtIO-blk正常生命周期12次循环及复位确认失败4组专项验收通过。当前故障注入验证的是软件保守隔离策略，不代表真实硬件持续DMA、IOMMU隔离或物理热插拔已完成。下一步统一VirtIO-net和VirtIO GPU正常停止、运行失败及资源隔离语义。

#### VirtIO-net与VirtIO GPU生命周期状态统一

VirtIO-net已区分主动停止与运行失败，增加failure_pending状态，并将RX回调期间的停止及异常复位统一延迟至回调返回后执行，避免回调仍持有DMA缓冲区指针时提前回收内存。设备状态检查增加DRIVER_OK验证。

VirtIO GPU增加独立runtime_failed状态，区分初始化失败、正常停止及运行期显示传输失败。保持原有GraphicsBackend软件回退契约。

AMD64及i386构建均已通过。当前修改尚需完整运行回归及独立生命周期专项验收。下一步在独立测试构建中验证网络及显示设备停止、正常重新初始化、DMA回收和故障隔离；网络协议栈运行期重建、TCP会话迁移及物理热插拔仍不属于已完成能力。

VirtIO-net及VirtIO GPU生命周期分类修改后的实际回归已通过：QEMU UEFI x64、APIC/HPET/LAPIC联合设备测试4/4，授权SSH Desktop及Headless测试2/2。块设备停止及重新绑定累计12次循环、DMA回收、RAW SHA256完整性、DHCP、SSH Exec、PTY和会话恢复均通过现有断言。DeviceRegistry独立状态机测试通过。上述结果证明正常通信及显示设备组合兼容性，尚不能替代网络和GPU独立停止及异常复位测试。

#### 三类VirtIO设备联合生命周期验收

独立VIRTIO_LIFECYCLE_FIXTURE构建及共享lifecycle_probe.h已完成。网络设备在Link/lwIP正式绑定前执行生命周期验证，GPU在Pacific显示后端发布前执行验证，避免影响已建立的TCP连接及应用绘制状态。

QEMU UEFI x64、APIC/HPET/LAPIC确定性时间环境下，四组联合生命周期验收全部通过：Desktop和Headless分别搭配宿主只读及可写RAW媒体。VirtIO-net完成12次、VirtIO GPU完成6次、VirtIO-blk完成12次停止及重新绑定，合计30次循环通过。

实际验证PCI设备ID、BAR资源、Bus Master关闭及重新开启、DMA物理页释放和恢复、网卡MAC一致性、GPU命令传输、块设备逻辑ID、Guest只读策略、DHCP、后台Ring3进程及RAW磁盘SHA256完整性。

下一步补齐网络及GPU复位确认失败后的资源隔离测试。当前正常停止验收限定在上层服务绑定前，不代表运行期TCP连接迁移、在线显示设备切换或物理热插拔能力已完成。

#### VirtIO-net与VirtIO GPU复位确认失败验收

独立VIRTIO_LIFECYCLE_FAULT_FIXTURE构建、--virtio-lifecycle-fault镜像入口及--lifecycle-fault验收入口已完成。QEMU UEFI x64、APIC/HPET/LAPIC环境下四组故障测试全部通过，累计网卡隔离4次、GPU隔离2次。已验证Quarantined及ResetUnconfirmed状态、BAR资源独占、DMA物理页和数据缓冲区地址保留、PCI Bus Master关闭、连续三次重新绑定拒绝、隔离设备不得发布至lwIP或Pacific加速后端。

故障条件下其他正常设备及后台Ring3进程继续工作，VirtIO-blk完成12次正常生命周期循环，四组临时RAW磁盘SHA256均保持不变。GPU软件后端选择已验证，但尚未验证故障后的实际屏幕显示内容。

三类VirtIO设备已具备经过QEMU验证的正常停止及保守故障隔离基础。故障注入模拟复位确认丢失，不代表物理硬件异常DMA或IOMMU隔离已完成。Phase 2继续推进设备中断驱动基础设施，动态设备卸载、热插拔及SMP并发资源管理仍待实施。

### Phase 2下一实施单元：设备中断与网络事件驱动基础

1. 审查现有IRQ分发、PIC/IOAPIC路由、PCI Interrupt Line/Pin及E1000中断寄存器，不假设PCI中断线等同于可靠的APIC GSI映射。
2. 建立受控设备IRQ注册、所有权及注销契约，支持中断屏蔽、设备状态确认和正确EOI顺序，禁止IRQ处理函数直接执行lwIP、动态内存分配或阻塞操作。
3. 优先实现E1000接收中断与主上下文延迟处理，保留有界轮询兼容路径及100Hz时钟事件唤醒机制。随后扩展至VirtIO-net，验证真实设备中断、共享中断处理及异常回退。
4. 通过中断计数、实际帧接收、DHCP、TCP/SSH、空闲CPU轮询次数及故障回退验证实现效果。仅收到中断不等于完成中断驱动网络。
5. MSI/MSI-X、ACPI PCI路由解析及完整动态热插拔根据实际平台依赖分步建设，不在路由或资源隔离尚未确认时启用未知设备中断。

设备生命周期实施单元完成后的默认启动回归12/12通过：BIOS、UEFI x64及UEFI IA32引导AMD64内核分别完成Desktop/Headless、有网/无网四组测试。正常镜像构建中的故障注入隔离检查通过。

设备IRQ源码审查发现：现有AMD64 IDT具备IRQ0-15入口，但每个IRQ仅保存一个处理函数，缺少设备所有权及共享中断分发契约；APIC当前仅配置IRQ0、IRQ1和IRQ12。E1000初始化明确屏蔽全部设备中断，RX处理仍采用16描述符轮询队列。因此不能直接将PCI Interrupt Line传入现有register_irq_handler并启用中断。需要先建立设备中断订阅、共享分发及安全路由验证机制。

#### 共享设备IRQ注册表

新增DeviceIrqRegistry及独立C++单元测试，测试已通过。每条受支持IRQ最多8个订阅者，每个设备只允许一个INTx订阅，拒绝保留IRQ、重复设备所有者及回调期间修改注册表。共享IRQ分发必须遍历所有订阅者，不因首个设备认领中断而提前退出，并记录分发、认领和未认领统计。

首版硬件集成限定AMD64、单BSP及固件已配置的PIC电平触发PCI路由。检查设备Active状态、PCI Interrupt Line/Pin、ELCR和既有IRQ所有权。禁止通过修改ELCR强行建立未经验证的路由。APIC PCI路由需要独立验证，不能使用ISA MADT路由替代PCI ACPI _PRT解析。后续E1000中断启用必须安排在APIC/PIC后端选择完成后，并实现中断风暴保护、有界延迟处理及轮询回退。当前仍未启用实际网络设备中断。

#### E1000 INTx接收中断首版实现

新增yuanxiangos.netirq=poll/intx启动策略及12项独立解析断言，全部通过。缺省、无效、重复及冲突配置均不得意外启用硬件中断。AMD64和i386构建通过。

E1000首版中断接收机制包括ICR读取、IMS/IMC控制、设备级中断屏蔽、共享IRQ订阅、RX延迟处理、有界描述符消费、20ms安全扫描、连续三次观察到漏通知后的轮询回退。硬件中断处理不直接调用lwIP，不执行动态内存分配，不阻塞。主上下文完成收包和中断重新使能。

仅在PIC/APIC后端选择完成后尝试启用INTx，当前只接受符合PCI Interrupt Line/Pin及ELCR条件的PIC路由。APIC模式下继续使用轮询，不将未经验证的PCI路由注册至IOAPIC。默认启动路径保持原有轮询行为。

下一轮验收必须证明真实硬件中断交付、实际RX数据处理、空闲描述符扫描减少、DHCP及SSH交互正常，并补齐未认领中断风暴保护与漏通知故障回退验证。当前不能宣称网络中断驱动已经通过运行验收，也不能将减少描述符扫描等同于整机功耗降低。

#### E1000 INTx首轮实际验收及UEFI路由限制

SeaBIOS PIC环境下Desktop/Headless、有网/无网四组测试全部通过，真实E1000 RX中断交付、延迟处理、空闲描述符扫描抑制及DHCP相关断言通过。授权SSH Desktop及Headless两组测试通过，包括Exec、PTY、严格主机身份验证、非法用户和密钥拒绝及会话恢复，测试期间未发生非预期轮询回退。

UEFI x64 PIC环境下实际INTx启用验收未通过。诊断确认E1000位于PCI 00:03.0，Interrupt Line=0x0b、Interrupt Pin=0x01，但ELCR0=0x00、ELCR1=0x00，固件未建立满足PCI INTx要求的PIC电平触发配置。驱动正确拒绝启用INTx并保留轮询，DHCP仍取得IPv4地址10.0.2.15，后台Ring3进程正常执行和回收。

该结果属于明确的平台路由限制，不是E1000无法收包。保留所有原有硬件安全检查，不直接修改ELCR，不将MADT ISA IRQ11描述视为PCI路由授权。新增独立的路由拒绝验收模式，保留原INTx成功验收的严格断言。后续继续实现中断风暴保护及真实漏通知回退，再推进MSI或经验证的IOAPIC PCI路由支持。

#### E1000 INTx跨固件路由兼容性验收

UEFI x64与IA32的PIC路由拒绝专项验收全部通过（8/8）。Desktop环境E1000位于00:03.0、IRQ11，Headless环境位于00:02.0、IRQ10，两者均为INTA，ELCR均为0。测试已改为关联实际PCI设备身份，不再固定PCI Slot或IRQ编号。

UEFI x64 APIC组合专项验收全部通过（4/4）。当前未实现可信PCI IOAPIC路由，因此明确拒绝E1000 INTx并保留轮询，APIC时钟中断、DHCP及后台进程执行不受影响。

累计完成16组启动专项验收，其中SeaBIOS PIC真实INTx交付4组、UEFI PIC安全拒绝8组、APIC安全拒绝4组；另有Desktop和Headless授权SSH测试2组通过。安全拒绝验收不等同于UEFI或APIC原生网卡中断支持。

下一步完善共享设备中断风暴隔离、真实接收通知丢失后的自动轮询回退，以及中断交付统计的准确性。上述能力在实际故障注入验收通过前不得标记为已完成。

#### Phase 2：设备IRQ可靠性与故障隔离验收

已实现共享设备IRQ线路级隔离机制：连续16次未认领中断触发隔离；两次主循环服务检查点之间累计256次中断触发独立分发预算保护。隔离状态保持至重启，禁止重新订阅或被传统专用IRQ处理程序重新启用。ISR内仅执行有界处理和控制器屏蔽，EOI仍由IDT负责，设备级清理及轮询回退在主循环执行。

E1000接收路径使用已消费中断事件序号区分实际硬件通知与软件延续处理，真实通知重置连续漏通知计数。20ms watchdog检查发现三次缺少通知的非空RX描述符后，自动退出INTx模式并保留轮询接收能力。

验收结果：共享IRQ注册表及风暴保护单元测试通过，AMD64独立Probe和正式内核编译链接通过，正常SeaBIOS INTx启动回归4/4通过。三类独立故障镜像在Desktop及Headless环境全部通过（6/6）：实际RX通知屏蔽、实际PCI INTx未认领风暴、实际PCI INTx持续认领风暴。每组均验证正常中断交付、故障注入、明确隔离原因、单次轮询回退及至少四个有效接收帧。风暴测试额外验证设备中断源关闭、PCI INTx禁用和订阅解除。

故障注入通过独立编译宏和独立输出目录隔离，正常内核已通过故障标记不存在检查。当前故障测试使用宿主机TCP流量触发真实DMA接收，但未建立授权SSH会话，不能将该结果描述为故障后SSH端到端恢复通过。下一步补充授权SSH故障恢复专项验收，并完成Phase 2剩余范围审查。

#### E1000中断故障后授权SSH端到端恢复验收

三类实际虚拟硬件中断故障的授权SSH恢复专项全部通过：

| 故障类型 | Desktop | Headless | 耗时 |
|---|---|---|---|
| RX通知丢失 | PASS | PASS | 39.5秒 |
| 未认领中断风暴 | PASS | PASS | 36.7秒 |
| 持续认领中断风暴 | PASS | PASS | 39.1秒 |
| 正常INTx SSH回归 | PASS | PASS | 34.4秒 |

累计6/6组故障后SSH恢复及2/2组正常SSH回归通过，总耗时149.7秒。每组故障测试均要求正常硬件中断交付、实际故障触发、正确保护原因、一次轮询回退、有效帧接收及回退后至少三次新建授权SSH连接。netstat、ps、free、ls、交互PTY、共享ShellSession、错误密钥和用户拒绝以及认证失败后的会话恢复均通过。

当前验证的是故障后新建TCP/SSH连接及服务可用性，不代表故障发生时已经存在的TCP连接能够无损保持。

package_iso.py新增网络IRQ故障镜像显式授权机制，限制故障内核路径及验收镜像输出目录。私有故障SSH镜像仅允许进入独立一次性测试目录，不覆盖普通部署镜像。正常SSH打包回归及独立loss故障镜像重新构建通过。

E1000 PIC INTx实施单元的当前QEMU功能及故障恢复验收完成。Phase 2继续建设VirtIO-net事件通知机制及可验证的设备生命周期管理，尚不能将物理热插拔、MSI/MSI-X、完整ACPI PCI路由或真实硬件验收标记为完成。

网络IRQ故障镜像打包负向安全专项3/3通过：缺少显式授权、非法输出目录及错误故障类型均被明确拒绝，退出码为2，未创建禁止的ISO文件。新增可重复执行的tests/x86_64/test_netirq_package_policy.py。

#### VirtIO-net接收中断实施设计

源码审查确认SplitQueue目前默认设置VIRTQ_AVAIL_F_NO_INTERRUPT，且每次完成请求时读取共享ISR Status寄存器。该寄存器具有读取清除语义，因此不能直接启用VirtIO-net中断，否则同步TX完成处理可能清除RX通知。

首先扩展SplitQueue，提供显式完成中断控制、非消费式Used Ring检查，以及由驱动选择ISR确认所有权的接口。默认行为保持不变，GPU、VirtIO-blk及i386继续沿用原轮询路径。VirtIO-net中断模式下仅启用RX队列通知，TX保持同步轮询，但不得读取并清除共享ISR。中断回调仅确认设备ISR、抑制RX通知及发布待处理状态；主上下文负责有界收包、重新提交接收缓冲区、恢复通知并检查重新使能竞争窗口。复用DeviceIrq线路隔离及20ms watchdog回退机制。

该实施单元处于in_progress，尚未完成实际VirtIO-net中断验收。

VirtIO-net首次SeaBIOS INTx实际验收未通过：PCI 00:03.0、IRQ11、INTA及ELCR1=0x0c路由验证成功，INTx模式启用、DHCP及后台进程执行正常，但缺少真实硬件RX通知及延迟处理成功标记。共享SplitQueue启动自检通过，E1000真实INTx兼容回归4/4通过。

当前主要待验证假设为单在途RX缓冲区在通知抑制状态下重新提交，QEMU可能在队列Notify操作期间立即完成接收请求，导致实际完成没有对应通知。修正为提交替换RX缓冲区前恢复完成通知，IRQ模式每轮最多消费一个缓冲区，并保留20ms watchdog和三次漏通知回退限制。增加主上下文实际IRQ及RX计数诊断，不修改测试成功条件。修复效果仍待实际运行确认。

#### VirtIO-net真实硬件通知时序修复结果

RX重新提交前恢复完成通知后，SeaBIOS Desktop已实际观察到一次PCI INTx分发、一次成功认领、一次RX完成通知及一个有效硬件通知接收帧。未认领中断数为0，watchdog漏通知数为0，空闲扫描跳过次数为229（0xe5），DHCP正常取得10.0.2.15。

本轮完整验收仍未通过，原因是缺少DEFERRED RX AND IDLE SCAN SUPPRESSION PASS标记。现有统计已证明真实硬件接收及空闲扫描抑制均发生，但日志检查仅位于收包处理尾部，空闲分支直接返回，导致先完成硬件收包、后发生空闲跳过时无法及时发布成功标记。

修复仅调整成功事件的报告时机：当实际硬件接收帧数非零且真正执行空闲扫描跳过时，在恢复CPU中断状态后报告一次成功事件。保留实际计数条件、20ms watchdog、三次漏通知阈值及全部原有验收断言。完整Desktop和Headless验收仍待重新执行。

#### VirtIO-net PIC INTx实际运行验收通过

AMD64及i386编译通过，SplitQueue新增通知控制及非消费式完成检查通过AMD64启动自检。实际QEMU专项运行累计12/12通过：SeaBIOS PIC真实中断模式4/4、UEFI x64 PIC安全拒绝4/4、UEFI IA32引导AMD64内核PIC安全拒绝4/4，均覆盖Desktop/Headless及有网/无网场景。

| 实际统计 | Desktop | Headless |
|---|---:|---:|
| PCI IRQ | 11 | 10 |
| 实际中断分发 | 1 | 1 |
| 成功认领 | 1 | 1 |
| 未认领中断 | 0 | 0 |
| RX硬件通知 | 1 | 1 |
| 有效硬件通知接收帧 | 1 | 1 |
| Watchdog漏通知 | 0 | 0 |
| 空闲扫描跳过 | 231 | 239 |

两种SeaBIOS网络场景均通过真实RX中断交付、延迟处理及空闲扫描抑制断言，DHCP正常取得10.0.2.15，未发生意外轮询回退。UEFI两种固件均因ELCR缺少电平触发配置而明确拒绝INTx，轮询网络正常。

当前VirtIO-net具备经过实际QEMU验证的单RX请求链中断通知基础。下一步验证授权SSH持续双向通信、反复RX/TX完成及共享ISR所有权，并补齐APIC安全拒绝、故障注入与默认轮询兼容性回归。当前结果不代表高吞吐、多RX队列或MSI/MSI-X支持已经完成。

#### VirtIO-net持续硬件通知与授权SSH验收

SeaBIOS PIC环境下，VirtIO-net Desktop及Headless授权SSH专项2/2通过，总耗时155.4秒。每种模式执行60秒持续通信测试，并要求至少32个实际硬件通知接收帧。真实TCP双向通信、严格主机身份验证、授权公钥认证、错误用户和密钥拒绝、Exec、交互PTY、共享ShellSession及会话恢复均通过。持续测试期间物理内存统计和进程清单保持稳定，未发生意外轮询回退、中断线路隔离或通知丢失保护触发。

UEFI x64 APIC组合专项4/4通过，VirtIO-net明确拒绝未经验证的PCI IOAPIC中断路由并保留轮询，APIC PIT交付、DHCP及后台进程执行正常。

当前VirtIO-net中断实施单元累计16组启动专项及2组持续SSH运行验收通过，包括重复无网卡场景。下一步验证实际RX完成通知抑制后的watchdog恢复，并复用共享IRQ故障隔离机制。默认轮询、单在途RX/TX链和同步TX策略保持不变。尚未实现MSI/MSI-X、多队列或物理热插拔。

#### VirtIO-net真实RX通知丢失专项验收

独立VIRTIO_NET_IRQ_LOSS_FIXTURE构建及专用镜像打包通过。SeaBIOS PIC环境下Desktop及Headless实际故障恢复测试2/2通过，耗时22.2秒。每组先验证真实硬件RX中断和空闲扫描抑制，再通过Available Ring通知控制位抑制设备完成通知，保留真实DMA接收和Used Ring更新。宿主机产生实际TCP流量后，生产watchdog连续观察到三次真实漏通知，自动回退轮询并成功交付至少四个有效接收帧。

两组均未发生共享IRQ线路隔离、设备DMA异常释放或E1000替代。E1000通知丢失测试脚本兼容回归1/1通过。正常VirtIO-net授权SSH专项日志已确认Desktop及Headless均达到32个实际硬件通知接收帧的验收门槛。

当前故障恢复专项尚未验证授权SSH端到端通信。下一步补齐该测试及故障镜像打包负向安全测试。

#### VirtIO-net通知丢失后的授权SSH恢复验收

SeaBIOS PIC环境下Desktop及Headless授权SSH故障恢复专项2/2通过，总耗时165.8秒。两组均验证三次真实RX完成通知丢失、watchdog自动轮询回退、至少四个有效接收帧，以及回退后至少三次新建授权SSH连接。

Exec、netstat、ps、free、ls、交互PTY、共享ShellSession、严格主机身份验证、错误用户和密钥拒绝及会话恢复均通过。每种模式额外执行60秒持续通信测试，物理内存统计及进程清单保持稳定。Headless四次采样的内存统计始终为Total 524160KiB、Free 503808KiB、Allocated 9572KiB、Reserved 10780KiB。

当前验证的是故障后新建连接和服务恢复，并非已建立TCP会话无损保持。VirtIO-net首版PIC INTx接收通知及漏通知恢复已经通过实际QEMU专项验收。完整MSI/MSI-X、可信PCI IOAPIC路由、VirtIO-net专用中断风暴故障注入及真实硬件验收仍未完成。

#### 网络中断实施单元最终默认路径回归

E1000及VirtIO-net故障镜像打包隔离负向测试7/7通过，正常内核不含两类网络IRQ故障注入标记。缺少授权、错误内核身份、非法输出目录及冲突故障授权均被拒绝，未生成禁止的ISO文件。

最新默认AMD64镜像运行回归共20/20通过：VirtIO-net在SeaBIOS、UEFI x64及UEFI IA32引导环境下共12组通过；E1000在SeaBIOS及UEFI x64环境下共8组通过。全部覆盖Desktop/Headless、有网/无网场景。其中UEFI x64 Desktop的VirtIO GPU与VirtIO-net组合验收2/2通过。默认网络策略继续使用轮询，未发生未经请求的INTx启用。

至此两种网络驱动均已具备经过QEMU验证的可选PIC INTx接收通知、有界主上下文处理、空闲扫描抑制、通知丢失自动回退及故障后授权SSH恢复能力。E1000额外完成两种真实虚拟硬件中断风暴专项验收。完整PCI MSI/MSI-X、可信IOAPIC PCI路由、通用事件等待及物理硬件验收仍未完成。

Phase 2继续保持in_progress，下一实施单元为E1000正常设备停止、DMA安全回收及稳定设备身份重新绑定，随后审查受控PCI设备重新发现和动态设备生命周期管理。

#### Phase 2：E1000设备生命周期实施边界

当前DeviceRegistry和DeviceBinding已提供Stopped、Failed、Quarantined状态以及设备资源所有权管理，VirtIO驱动已具备停止、复位确认和DMA回收能力。E1000目前仅具备初始化失败后的复位与资源回收路径，尚无正常停止和重新绑定接口。

本实施单元首先实现E1000在Link及lwIP注册前的受控停止和重新初始化，验证同一PCI BDF对应稳定DeviceId、设备状态迁移、DMA资源回收及恢复后的实际网络通信。停止过程必须阻止继续收发，确认设备中断源关闭及复位完成，验证PCI Bus Master已禁用后才允许回收DMA；无法确认时进入Quarantined状态，禁止重新绑定。

现阶段不提供运行中网卡切换、在线网络协议栈解绑、TCP会话迁移、PCI物理热插拔或IOMMU隔离。这些能力必须分别建立上层协议状态清理和平台设备事件管理机制后再实施。以上为待实施及验收要求，不代表已经完成。

#### E1000受控设备生命周期首轮验收结果

已实现E1000::stop_before_attach()，限定在Link/lwIP注册及IRQ订阅之前执行。支持停止收发、屏蔽设备中断、确认设备复位、验证PCI Bus Master关闭、DMA安全回收及原PCI设备重新绑定。增加轮询重入保护，禁止接收回调期间停止设备。已绑定网络协议栈时拒绝停止，不提供在线网卡切换。

SeaBIOS Desktop及Headless正常生命周期验收2/2通过，共完成6轮停止及重新绑定。每轮准确回收17个DMA物理页，重新初始化后恢复原有页统计、DeviceId、PCI BDF、BAR和MAC地址，最终成功获取DHCP地址。

独立复位确认丢失故障镜像验收2/2通过。两种模式均验证Quarantined状态、原DMA地址及页统计保持、三次重新绑定拒绝、无网络协议栈附加及无IPv4地址。此测试模拟复位确认不可用，不代表真实物理设备复位故障已验证。

上述四组同时通过VirtIO块设备数据完整性及边界检查、核心运行时后台任务验收和临时RAW磁盘SHA256一致性检查。UEFI生命周期兼容性、正式镜像回归及打包入口隔离仍待后续验收。

#### E1000生命周期跨固件验收补充

正常停止及重新绑定专项累计8/8通过，覆盖SeaBIOS、UEFI x64、UEFI IA32及Desktop/Headless，共24轮完整设备生命周期。UEFI x64额外覆盖宿主机只读及可写临时磁盘。复位确认丢失专项累计4/4通过，覆盖SeaBIOS和UEFI x64。原VirtIO-net/GPU/Blk正常及故障生命周期兼容回归4/4通过。上述累计16组专项运行验收均通过，临时RAW磁盘完整SHA256保持一致。

当前设备停止及重新绑定仅支持上层网络协议栈附加前的受控操作，不代表已支持动态物理热插拔。

#### 设备生命周期镜像隔离验收

package_iso.py新增--allow-device-lifecycle normal/fault显式授权机制，对内核路径、专项标记、输出目录、镜像名称以及授权冲突实施校验，禁止生命周期专项内核进入普通发布镜像或私有SSH部署镜像。负向打包测试12/12通过，合法正常及故障专项镜像重新打包成功。最新默认内核及Desktop/Headless混合启动验收镜像构建成功，所有E1000和VirtIO生命周期专项标记均未混入默认内核。

#### PCI受控重新发现与设备存在性管理

E1000生命周期实施后的默认运行回归8/8通过。DeviceRegistry新增独立DevicePresence状态（Present、Missing、IdentityChanged），设备消失和BDF身份变化均不会自动释放资源、回收DMA或复用DeviceId。缺失及身份变化状态在本次启动期间保持锁定，禁止重新探测和激活；即使驱动提交乐观停止确认，注册表也不会将缺失设备的资源所有权标记为安全释放。相关宿主机C++17单元测试已通过。

PCI::rescan_inventory提供显式主上下文重新发现接口，仅访问PCI配置空间进行身份核对及新设备登记，不修改设备寄存器、不重新定长BAR、不自动绑定驱动。当前尚未接入自动运行时扫描，真实QEMU重复扫描验收待完成。注册表资源所有权保护不能替代驱动DMA安全检查，也不代表已经支持物理热插拔、在线移除或网络协议栈动态解绑。

#### PCI只读重新扫描实际运行验收

PCIInventoryProbe已接入yuanxiangos.runtime_probe=1诊断启动路径，在全部设备初始化及中断配置完成后、后台测试进程启动前执行。普通启动不执行额外全总线扫描。

SeaBIOS、UEFI x64、UEFI IA32三种固件路径累计12/12通过，共36轮真实PCI配置空间重复扫描，覆盖Desktop/Headless、有网/无网、E1000、VirtIO-net及VirtIO GPU。设备清单、稳定DeviceId、驱动状态、资源归属、BAR寄存器、PCI Command、IRQ路由和物理内存页统计保持一致，扫描后后台进程及网络正常工作。

DeviceIrq订阅入口新增设备存在性与实际PCI Vendor/Device身份校验，拒绝不存在或身份不匹配的设备申请中断资源。当前只读扫描验证限定于稳定拓扑，真实新增设备发现、设备移除事件、驱动动态解绑和物理热插拔尚未验收。

PCI重新扫描补充验收：UEFI x64活动VirtIO-blk/net/GPU组合4/4通过，覆盖宿主只读及可写临时磁盘；SeaBIOS PIC INTx与E1000/VirtIO-net组合8/8通过，其中包含重复无网卡场景。结合此前12组，累计24组运行验收、72轮真实PCI配置空间只读扫描通过。块设备数据完整性、RAW SHA256、真实网络中断交付及后台任务执行均通过相应断言。

#### 下一实施单元：设备变化事件与安全移除基础

实施状态：in_progress。先建立固定容量设备变化事件记录与主上下文消费契约，事件仅表示发现、缺失及身份变化，不表示DMA已经静默，也不自动释放BAR或设备所有权。后续优先选择已经支持逻辑离线的只读VirtIO-blk作为受控热插拔实施对象。网络及GPU在线移除必须等待相应上层解绑契约。禁止直接启用未经验证的全设备自动热插拔。

#### 设备变化事件基础设施实施进展

新增固定256项DeviceEventQueue及DeviceRegistry集成，提供Discovered、Missing、IdentityChanged三类事件，采用单调序号、FIFO消费及溢出锁定机制。启动初始清单不产生变化事件，重复状态观察不重复通知；队列溢出时仍保留完整注册表状态，消费者必须进行完整记录协调后才能清除溢出标志。独立事件队列与注册表集成单元测试均通过。

VirtIO-blk下一步进入实际设备身份丢失保护验收：确认设备缺失或身份变化后停止提交请求、不再访问对应MMIO、不尝试对未知控制器执行复位、保留原DMA资源及逻辑设备ID，并拒绝重新绑定。该保护不等同于IOMMU隔离，也不能消除异步物理设备移除与正在执行的MMIO操作之间的全部竞争窗口。暂不启用自动全总线扫描与自动新设备绑定。

VirtIO-blk设备身份保护接入后的AMD64构建及UEFI x64联合设备运行回归4/4通过，覆盖Desktop/Headless及宿主只读、可写临时磁盘。原有160次重复读取、三轮停止重新绑定、PCI清单一致性、设备事件序号及RAW SHA256断言均通过。当前尚未验证真实设备消失，下一步通过独立QEMU设备变化专项验证。

#### PCI真实新增设备发现专项验收

独立PCI_CHANGE_FIXTURE构建、专用镜像打包及QMP自动化测试已完成。SeaBIOS Desktop及Headless实际运行专项2/2通过，总耗时10.5秒。

测试在原VirtIO-blk完成数据读取、三轮停止重新绑定及后台Ring3进程回收后，通过QMP向独立QEMU实例新增第二个只读VirtIO-blk设备。Guest实际PCI重新扫描确认新设备、分配稳定DeviceId、生成唯一Discovered事件，后续重复扫描不产生重复事件，不自动绑定新增设备。物理内存统计保持稳定，两个独立临时RAW磁盘的完整SHA256均未改变。

当前已验证运行期真实PCI新增设备发现，不等同于完整热插拔。下一步验证未绑定设备移除、BDF复用拒绝及活动块设备身份丢失后的DMA隔离。实际设备移除必须由Guest配置空间观测确认，不能仅凭QMP device_del命令返回成功判定。

#### PCI设备移除阻塞原因确认

连续两次SeaBIOS Headless移除专项均未通过。第二次通过QMP query-pci确认，device_del请求发出15秒后，added-blk仍实际存在于PCI 00:10.0，Vendor=0x1af4、Device=0x1042。因此未出现Guest设备缺失标记并非已证实的扫描遗漏，而是虚拟设备尚未完成移除。

当前PIIX4_PM启用了ACPI PCI热插拔，YuanxiangOS尚不具备完整AML执行、SCI/GPE处理及ACPI eject握手能力。下一步保留传统ACPI移除测试作为未通过记录，探索独立Q35 PCIe原生热插拔控制器路径。仅在专项构建和明确识别的测试拓扑中验证标准PCIe Slot Capability、Slot Status及Slot Control协议，不修改默认生产平台配置，不直接操作未知ACPI端口。

PCIe Root Port Capability解析及Slot Control编码独立C++17单元测试已通过（PCIE_SLOT_CONTROL_TEST_PASS）。此前两次编译失败均为测试源码编辑损坏，已恢复Fixture结构和main入口，未降低断言标准。Q35原生PCIe专项QMP拓扑配置已接入并通过Python语法检查。真实Root Port能力及移除握手尚待运行验收，生产内核未启用槽位电源控制。

Q35原生PCIe专项首次只读发现测试未通过：独立镜像构建成功，QMP新增设备请求返回后45秒内未出现DEVICE DISCOVERY PASS。当前尚未确定具体原因，可能涉及空Root Port下游总线编号、槽位电源状态或PCIe链路可见性。保留失败记录，新增Guest桥接配置及宿主QMP拓扑诊断。不将QMP请求成功视为Guest设备发现成功，当前未执行槽位电源控制及实际设备移除。

#### Q35原生PCIe发现失败的进一步定位

第二次Q35 Headless只读发现专项仍未通过。QMP确认Root Port位于00:10.0（Vendor=0x1b36，Device=0x000c），新增VirtIO-blk设备实际挂接于01:00.0（Vendor=0x1af4，Device=0x1042）。桥接总线编号为Primary=0、Secondary=1、Subordinate=1，已排除下游总线编号未分配这一假设。

Guest首次读取Root Port的PCIe Capability偏移为0x54，Slot Capabilities=0x000a007b，Slot Control=0x07c0，Slot Status=0x0000。其中Slot Capabilities明确声明Power Controller Present及Hotplug Capable，Slot Control的Power Controller Control bit10置位，表示空槽位初始处于关闭状态。当前优先怀疑设备新增后尚未完成原生PCIe槽位上电握手。需结合设备新增后的最新Slot Status、Slot Control及实际PCI配置空间读取结果进一步确认。

后续仅允许在独立PCI_CHANGE_FIXTURE测试内，对明确识别的Q35测试Root Port执行受控槽位上电操作。必须验证目标桥接总线、固定测试拓扑、设备存在性、无活动驱动及资源所有权冲突，不修改BAR、总线编号或生产内核默认行为。当前尚未完成该操作及其验收。

#### Q35原生PCIe槽位上电及新增设备发现验收

已确认此前两次Q35新增设备不可见的原因：空Root Port初始Slot Control=0x07c0、Slot Status=0x0000；QMP新增设备后Slot Status变为0x0049，而Slot Control仍为0x07c0，设备存在但槽位电源尚未开启。

独立PCI_CHANGE_FIXTURE新增受控槽位上电逻辑，仅允许经过验证的Q35 Host Bridge及00:10.0 Root Port、下游Bus1、初始空槽位且无驱动资源占用的专项拓扑。清除Slot Control bit10后，实际回读0x03c0，Slot Status变为0x0059（包含Command Completed）。Guest成功读取01:00.0 VirtIO-blk设备配置空间，PCI Command=0x0000，未启用I/O、Memory Decode或Bus Master。

PCIe Slot Control独立单元测试通过，专项内核构建及打包通过，Headless实际PCIe新增设备发现验收1/1通过，耗时4.9秒。稳定DeviceId、唯一发现事件、不自动绑定及两个临时RAW磁盘SHA256一致性均通过。当前尚未执行设备移除，槽位控制代码仍限定于独立专项内核，不属于正式生产热插拔接口。

#### Q35原生PCIe设备变化完整生命周期验收

Desktop与Headless专项镜像均已通过真实QMP设备新增、移除及同BDF重新插入测试，完整验收2/2通过，耗时分别为7.8秒和7.4秒。

验收覆盖：初始空槽位验证、PCIe槽位上电、配置空间可见性、唯一Discovered事件、稳定DeviceId、插入事件W1C确认、实际移除请求、未绑定设备及DMA禁用检查、槽位断电、配置空间消失、Missing事件、同BDF重新插入及退休DeviceId复用拒绝。QMP query-pci同时确认原设备实际移除且原有活动块设备仍存在。

宿主测试修复：QEMU移除VirtIO设备时可能同时释放旧drive后端，因此重新插入使用独立replacement只读RAW后端。original、added、replacement三个临时磁盘均通过SHA256完整性检查。

边界：当前完整生命周期属于Q35专用测试拓扑下的未绑定PCIe设备管理验收，槽位操作限定于YUANXIANGOS_PCI_CHANGE_FIXTURE。尚不支持生产环境通用PCIe热插拔、动态BAR分配、活动设备安全移除、任意PCIe拓扑管理或ACPI热插拔控制。后续继续验证活动设备停止、DMA资源安全回收及设备身份失效后的隔离。

#### 下一实施单元：活动VirtIO-blk受控移除

实施状态：in_progress。复用现有VirtioBlk::stop()及DeviceRegistry生命周期机制，不引入第二套驱动停止逻辑。

专项测试使用启动时已位于Q35 Root Port下、由固件配置BAR的唯一只读VirtIO-blk设备，首先通过现有BlockProbe真实数据读取及停止重新绑定验收，再接收实际QMP移除请求。必须按顺序完成以下门控：

1. 确认目标Root Port、唯一子设备、活动驱动、PCI身份及资源所有权。
2. 阻止新I/O请求，确认没有正在执行的块设备请求，注销后端并保留逻辑DeviceId。
3. 完成VirtIO硬件Reset确认及PCI Bus Master禁用，验证DMA释放及DeviceRegistry Stopped状态。
4. 仅在全部停止门控通过后执行槽位断电；停止失败或Reset无法确认时禁止执行槽位断电，并遵守现有DMA隔离策略。
5. 通过真实PCI配置空间扫描确认设备消失及唯一Missing事件，拒绝读取已离线逻辑设备，拒绝重新绑定已退休PCI身份。
6. 宿主QMP确认设备实际移除，验证临时RAW磁盘SHA256一致性，并在Desktop和Headless分别执行完整运行验收。

设备身份意外丢失保护应与正常停止后移除分开验收。禁止为了制造故障而故意让仍在工作的DMA设备直接断电。正常停止测试通过不能替代身份丢失隔离验收。所有新增槽位控制操作仍限定于独立专项内核，不扩大默认生产内核的硬件控制范围。

#### 活动VirtIO-blk受控移除验收结果

已实现启动时由固件配置BAR并绑定驱动的Q35 PCIe VirtIO-blk设备受控移除专项。Desktop及Headless真实运行验收2/2通过，耗时分别为4.6秒和4.3秒。

两种模式均通过160次重复读取、三轮停止重新绑定以及移除前额外真实数据读取。QMP发起移除请求后，Guest先逻辑离线、确认设备Reset、关闭Bus Master、释放DMA，再执行槽位断电。随后通过实际PCI配置空间读取确认设备消失，产生唯一Missing事件，保留原PCI及逻辑块设备ID，拒绝离线读取及重新绑定。宿主QMP确认设备实际移除，临时RAW磁盘SHA256一致。

原未绑定设备完整PCIe生命周期回归2/2通过，传统PCI设备发现回归2/2通过。默认AMD64内核及混合启动验收镜像重新构建成功，UEFI x64 VirtIO-blk/net/GPU组合回归4/4通过，覆盖Desktop/Headless及宿主只读和可写磁盘。

新增PCI专项镜像打包隔离测试9/9通过。专项槽位控制代码未混入普通内核。当前累计6组本轮PCI设备变化运行验收和4组普通内核联合设备回归通过。

当前活动设备安全移除仍限定于经过识别的独立Q35测试环境、单个只读VirtIO-blk设备及无未完成请求的主上下文。尚未验证设备意外消失时的DMA隔离、移除过程中Reset确认失败时的断电拒绝，以及真实物理硬件通用热插拔。

#### 活动PCIe设备移除失败及身份隔离验收

三类故障专项累计6/6通过，覆盖Desktop与Headless。Reset确认丢失2/2，总耗时10.4秒；Missing身份观察2/2，总耗时10.3秒；IdentityChanged身份观察2/2，总耗时10.4秒。

Reset确认丢失测试验证真实硬件复位和Bus Master关闭后，故意不向驱动提供成功确认，驱动进入Quarantined状态，保留DMA及BAR资源声明，拒绝重新绑定，槽位保持上电。Missing和IdentityChanged测试先安全静默真实控制器，再注入身份观察，通过现有service_presence路径实现逻辑离线、资源隔离、唯一事件及退休身份锁定。后续真实PCI扫描不会恢复已退休身份。

全部六组均通过离线读取拒绝、三次重新绑定拒绝、物理内存页统计保持、QMP设备仍存在及临时RAW磁盘SHA256一致性检查。

同时强化正式VirtIO-blk停止确认条件，PCI Command回读为0xffff时不得确认DMA已经安全停止。故障注入逻辑仅编译于YUANXIANGOS_PCI_CHANGE_FIXTURE专项内核，通过明确启动参数启用。

验收边界：上述三类故障属于安全模拟，不代表已验证真实物理设备突然拔出、活动DMA期间链路丢失或IOMMU硬件隔离。正常受控移除与故障隔离已分别取得运行证据。

#### Phase 2 PCI设备生命周期最终回归

三类故障专项完成后，已恢复无故障参数的正常PCI专项镜像。活动VirtIO-blk真实受控移除回归2/2通过，总耗时8.4秒；未绑定PCIe设备新增、移除及退休BDF复用拒绝回归2/2通过，总耗时15.9秒。默认AMD64内核重新构建成功，专项打包隔离9/9通过，UEFI x64联合设备回归4/4通过，总耗时50.2秒。

当前已建立设备发现、资源登记、驱动绑定、停止、DMA安全释放、存在性事件及失败隔离的基础生命周期。Q35专项已验证受控热插拔，但生产通用热插拔仍未实现。PCIe动态BAR分配、ACPI eject、MSI/MSI-X、IOMMU、真实硬件突然拔出及网络/GPU运行期解绑仍属于后续扩展范围。

下一实施单元优先完善正式运行时设备维护入口和VirtIO-blk存在性协调，使已观察到的设备身份失效能够在普通内核主上下文中完成逻辑离线，不依赖专项测试循环。禁止默认执行高频全PCI总线扫描，保持低功耗目标。

#### 正式Core Runtime设备存在性维护验收

已将VirtIO-blk存在性协调接入AMD64 Core Runtime主循环，维护间隔1000ms，复用现有运行时唤醒机制，不新增周期性中断，不执行全PCI总线扫描，不自动绑定设备或控制槽位电源。

默认AMD64构建成功，UEFI x64 VirtIO-blk/net/GPU联合设备回归4/4通过，耗时48.9秒。

Missing及IdentityChanged故障专项已改为等待正式Core Runtime维护入口完成隔离，不再由故障测试分支直接调用service_presence。两种身份异常分别在Desktop及Headless运行验收，累计4/4通过，每类耗时12.4秒。全部通过运行时维护隔离标记、DMA保留、逻辑离线、唯一事件、重新绑定拒绝、槽位保持上电及RAW SHA256一致性断言。

该结果证明正式运行时维护路径能够处理已记录的设备身份异常，但仍不代表真实物理突然拔出、任意设备自动热插拔或IOMMU隔离已经完成。

正式运行时设备维护接入后的活动VirtIO-blk正常受控移除最终回归2/2通过，总耗时8.4秒。正常专项镜像已恢复，无故障注入启动参数残留。

#### Phase 2：MSI/MSI-X中断基础设施

实施状态：in_progress。当前IDT已使用0x00-0x1f CPU异常、0x20-0x2f传统IRQ、0x40 Local APIC Timer、0x80 Ring 3系统调用及0xff APIC Spurious向量。首版消息中断预留0x50-0x5f共16个专用向量，与上述现有向量完全分离。

首先实现纯软件消息中断向量所有权登记、PCI MSI/MSI-X Capability解析、xAPIC消息地址及数据编码。向量必须具有独占设备所有权；不允许未确认静默的设备释放并复用向量。初期采用启动生命周期内不复用退休向量的保守机制。

后续依次实现IDT入口、Local APIC ISR/EOI核验、真实硬件消息中断交付、设备通知屏蔽及故障回退。MSI与MSI-X必须分别验证。现阶段不修改硬件消息中断寄存器，不启用未知设备的消息中断，不改变默认PIC路径。完整MSI/MSI-X功能仍未实现。

MSI/MSI-X纯软件基础组件已完成首轮单元测试，累计3/3通过：MSI_MESSAGE_ENCODING_TEST_PASS、MSI_VECTOR_REGISTRY_TEST_PASS、PCI_MSI_CAPABILITY_TEST_PASS。覆盖16个专用向量的消息编码及独占所有权、退休向量不复用、回调重入拒绝、资源耗尽、PCI Capability链合法性、32/64位MSI布局及MSI-X Table/PBA资源边界。当前尚未接入实际IDT消息中断分发及设备硬件通知。

#### MSI独立中断入口及兼容性回归

AMD64已接入0x50-0x5f共16个DPL0消息中断入口、独占向量注册表、设备身份验证、Local APIC ISR确认及独立EOI路径。汇编入口表改用同段相对偏移，消除64位跨段绝对重定位错误，保留原有编译警告检查。

AMD64编译、链接及Multiboot2检查通过。nm确认16个入口及原有系统调用和APIC Timer入口全部存在，objdump确认中断入口目标文件仅保留原有PC32相对重定位。

默认PIC联合设备运行回归4/4通过，耗时49.2秒；显式APIC联合设备运行回归2/2通过，耗时24.9秒。全部通过块设备数据、边界及RAW SHA256检查。当前尚未启用实际设备MSI/MSI-X通知，因此上述6组属于兼容性回归。

下一步优先建立受控MSI-X单向量通知机制，以现有VirtIO-net RX队列作为首个实际设备消费者。保留现有20ms watchdog、三次漏通知回退及默认轮询策略。必须先实现设备中断源屏蔽、回调所有权、队列向量选择和安全退休，再允许硬件发送消息中断。


#### VirtIO-net单向量MSI-X实际运行及SSH故障恢复验收（2026-12-23）

已实现AMD64单BSP、xAPIC环境下的首版MSI-X设备通知机制。Platform::Msi::MsixDevice负责PCI Capability校验、已登记BAR资源映射、Table/PBA边界检查、Function Mask、向量独占登记、消息编程及安全退休。VirtIO PCI Transport负责登记MSI-X所需BAR。仅使用既有设备资源，不重新分配BAR。

通过显式启动参数 `yuanxiangos.irq=apic yuanxiangos.netirq=msix` 请求VirtIO-net RX消息中断。配置期间保持Function Mask及各Table Entry屏蔽，仅为RX队列分配一个向量；TX及设备配置变化继续使用轮询。RX中断处理不读取传统PCI ISR，不直接执行lwIP，主上下文继续负责DMA完成消费、缓冲区重新提交及网络协议处理。

保留20ms安全扫描、连续三次真实漏通知后的轮询回退。新增连续16次未认领消息及每次主上下文检查点之间256次消息分发的保护逻辑。故障停用执行通知抑制、Function Mask、队列向量清除、MSI-X关闭及向量退休；无法确认安全时进入保守错误处理。向量在本次启动生命周期内不重复使用。消息风暴保护目前尚未经过专项硬件故障注入验收。

| 验收项目 | 实际结果 | 耗时 |
|---|---|---:|
| UEFI x64 APIC MSI-X基础运行 | 4/4通过，含两个无网场景 | 42.5秒 |
| SeaBIOS PIC MSI-X安全拒绝 | 4/4通过，含两个无网场景 | 32.0秒 |
| UEFI x64正常MSI-X SSH及持续通信 | 2/2通过，每种模式60秒 | 266.0秒 |
| UEFI x64 MSI-X通知丢失及SSH恢复 | 2/2通过，恢复后每种模式60秒 | 270.9秒 |
| SeaBIOS E1000/VirtIO-net PIC INTx回归 | 8/8通过，含重复无网场景 | 67.5秒 |

正常MSI-X网络场景均使用向量0x50，实际DHCP地址为10.0.2.15。初次统计均观察到1次消息分发、1次认领、1个硬件RX帧、0次未认领及0次watchdog漏通知；Desktop与Headless分别执行225及237次空闲扫描跳过。正常SSH持续验收均达到32个实际硬件通知RX帧，内存统计和进程清单保持稳定。故障SSH验收均按顺序观察到真实MSI-X通知、通知抑制、恰好三次漏通知、一次轮询回退及回退后有效RX交付，并成功建立后续授权SSH连接，未出现DMA资源隔离或驱动停止失败。

标准YuanxiangOS仍保持默认PIC/PIT和网络轮询策略。当前结果证明单向量VirtIO-net MSI-X RX及通知丢失恢复在上述QEMU环境有效，不代表普通PCI MSI、多向量MSI-X、TX异步中断、通用PCI IOAPIC路由、已建立TCP连接无损恢复、物理硬件或整机功耗验收完成。Phase 2仍为in_progress。

MSI-X故障镜像打包隔离扩展验收11/11通过，耗时5.3秒。覆盖原E1000三组、VirtIO-net INTx四组及MSI-X四组负向打包检查。缺少授权、非法输出路径、错误内核身份和冲突授权均按预期拒绝，未生成禁止的ISO。正常内核不含网络IRQ故障注入标记。

#### 普通PCI MSI首轮实际硬件消息验收（2026-12-25）

此前两轮UEFI x64 Desktop普通MSI专项未通过。诊断日志确认MSI Control=0x0081，消息地址=0x00000000fee00000，消息数据及向量=0x50，PCI Command=0x0403。EDU设备中断状态为1，但首条消息未进入驱动回调。

独立YUANXIANGOS_MSI_PROBE_FIXTURE调整为仅对QEMU EDU测试设备启用PCI Bus Master，保持传统INTx禁用，不配置EDU DMA引擎；测试结束后关闭Bus Master并回读确认。未修改公共APIC分发路径及正式内核默认策略。

独立Desktop/Headless混合专项镜像重新构建及打包成功，耗时131.4秒。UEFI x64、传统PC拓扑、Desktop首轮实际运行验收1/1通过，耗时7.6秒。通过32次真实虚拟PCI MSI消息交付、EOI、退休向量回调隔离、PCI只读重新扫描及后台进程执行回收断言。结果支持此前Bus Master禁用导致消息无法交付的判断。

当前尚需完成Headless、Q35及UEFI IA32兼容性验收、专项镜像负向打包测试和安全停止路径审查。此结果不代表真实物理PCI设备、多消息MSI、通用中断重映射或全部Phase 2功能已完成。

#### 普通PCI MSI跨平台运行验收

普通PCI MSI专项累计6/6通过，共192次实际虚拟硬件消息交付。UEFI x64传统PC拓扑Desktop/Headless分别耗时7.6秒、5.9秒；UEFI x64 Q35 Desktop/Headless合计10.6秒；UEFI IA32传统PC拓扑Desktop/Headless合计12.2秒。累计运行耗时36.3秒。

首组完整诊断确认PCI Command=0x0407、MSI Control=0x0081、消息地址0xfee00000、向量0x50，实际分发32次、认领32次、未认领0次。全部六组通过硬件消息交付、EOI、退休向量回调隔离、PCI只读重新扫描及后台Ring3进程执行回收。

当前已取得普通64位地址单消息PCI MSI实际QEMU运行证据。尚未验证32位地址MSI设备、Per-vector Mask硬件、多个消息并行交付、真实物理设备及MSI专项异常停止路径。下一步完成资源安全审查、专项镜像隔离测试及正式内核兼容性回归。

普通PCI MSI专项镜像负向打包隔离测试11/11通过，耗时1.7秒。覆盖缺少显式授权、非法输出目录、正式内核误用专项授权、专项内核复制至非授权路径、错误目标架构，以及SSH、E1000 IRQ、VirtIO IRQ、正常及故障设备生命周期、PCI拓扑专项授权冲突。全部拒绝路径均返回预期错误，未生成禁止的ISO文件。现有正式内核不含MSI专项标记。

#### MSI/MSI-X安全退休强化及运行回归

普通MSI与MSI-X准备阶段统一要求PCI Memory Decode及Bus Master启用、传统INTx禁用。DMA及Bus Master关闭仍由设备驱动负责。普通MSI Mask Register操作增加独立PCI身份复核，避免设备消失时将全1读取值误认为屏蔽成功。MSI-X准备失败后的向量退休增加PBA及Local APIC向量空闲确认，无法确认静默时保守隔离向量。

最新正式AMD64内核编译、链接及Multiboot2检查通过，耗时49.2秒。MSI消息编码、向量所有权登记、PCI Capability解析及MSI-X Table边界四项C++17独立单元测试4/4通过，启用-Werror，耗时4.1秒。

最新普通MSI专项镜像构建成功，UEFI x64 PC Desktop/Headless运行回归2/2通过，耗时12.1秒，额外验证64次实际虚拟硬件消息。结合此前跨平台专项，累计8组运行通过、256次实际消息交付。最新专项镜像打包隔离11/11通过，耗时1.9秒。

最新正式内核UEFI x64 APIC VirtIO-net MSI-X运行回归4/4通过，耗时48.7秒，覆盖Desktop/Headless、有网/无网两类场景。两个实际网络场景均成功启用向量0x50。当前尚未完成新的异常停止专项及MSI-X中断风暴专项，不将正常回归结果作为异常路径验收证据。

#### MSI/MSI-X安全强化后的服务器功能回归

最新正式默认PIC/PIT及网络轮询联合设备镜像构建成功，耗时126.7秒。UEFI x64 VirtIO-blk/net/GPU联合运行回归4/4通过，耗时58.3秒，覆盖Desktop/Headless及宿主只读、可写临时磁盘。数据完整性、越界拒绝及RAW SHA256一致性全部通过。

Headless正常MSI-X授权SSH专项1/1通过，耗时145.4秒，实际使用向量0x50并达到32个硬件通知RX帧。MSI-X通知丢失及授权SSH恢复专项1/1通过，耗时159.9秒。两个专项均通过60秒持续通信、Exec、PTY、共享ShellSession、严格主机身份验证、错误用户及密钥拒绝与会话恢复。两组各四次物理内存采样均保持Total 523216KiB、Free 499024KiB、Allocated 9572KiB、Reserved 14620KiB，进程清单稳定。

上述结果证明最新安全退休修改未破坏已验证的默认联合设备、单向量MSI-X网络及通知丢失恢复路径。普通MSI异常停止及MSI-X风暴路径仍需独立验收。

#### 消息中断初始化及DMA释放安全门控

EDU专项调整为先关闭Bus Master及INTx，在确认MMIO映射、设备标识、设备中断状态及驱动所有权后才启用Bus Master。新增实际PCI Bus Master禁用时的MSI准备拒绝测试，要求不分配向量、不注册回调、不进入错误隔离状态，随后正常启用并完成消息交付。

VirtIO-net停止路径修复：此前中断停用失败仅设置failed标志，后续设备复位成功仍可能释放DMA。现要求中断静默、设备复位及PCI Bus Master关闭全部确认后才允许DMA释放，并拒绝PCI Command全1读取结果。已隔离的MSI-X状态不得被后续停止调用误认为安全。

正式AMD64内核编译、链接及Multiboot2检查通过，耗时9.9秒。最新普通MSI专项镜像构建成功，耗时126.8秒；UEFI x64 PC Desktop/Headless专项2/2通过，耗时13.2秒。新增Bus Master禁用拒绝断言和原有32次消息、EOI、退休向量隔离及后台执行断言均通过。累计普通MSI专项10组运行通过，共320次实际虚拟硬件消息。VirtIO-net最新DMA释放门控仍需专项运行验证。

#### VirtIO-net中断停止确认丢失及DMA隔离验收

新增irq_teardown_unconfirmed锁定状态，确保INTx或MSI-X停用失败不会因后续interrupt_mode清零而丢失。设备停止必须同时满足中断静默、设备复位及PCI Bus Master关闭确认，才能释放DMA资源。

独立生命周期故障内核新增yuanxiangos.netstopfault=irq启动参数，在网络协议栈附加前模拟中断停止确认丢失，复用正式shutdown及DeviceRegistry隔离路径。原设备复位确认丢失模式保持独立。

专项内核编译、链接及Multiboot2检查通过，耗时45.1秒；独立镜像构建及打包通过，耗时123.6秒。UEFI x64 Desktop和Headless专项2/2通过，耗时12.4秒。全部通过原DMA地址保留、物理内存统计稳定、设备资源声明保留、三次重新绑定拒绝、后台进程执行、块设备数据完整性及RAW SHA256一致性检查。

该专项验证的是中断停止确认结果丢失后的保守资源隔离，不代表实际MSI-X消息风暴或真实物理中断控制器故障验收。下一步恢复原生命周期故障镜像启动参数并执行兼容回归，确认正式内核未包含专项注入代码。

IRQ停止确认丢失专项完成后的兼容回归：原设备复位确认丢失镜像恢复成功，Desktop/Headless运行2/2通过，耗时11.9秒。正式默认内核及混合验收镜像重新构建成功，耗时114.0秒；生命周期镜像打包隔离12/12通过，耗时1.5秒；UEFI x64默认VirtIO-blk/net/GPU联合设备回归4/4通过，耗时60.9秒，全部通过数据完整性、越界拒绝及RAW SHA256一致性检查。

最新IRQ停止锁定机制完成后的MSI-X正常运行回归4/4通过，耗时49.8秒，覆盖UEFI x64 Desktop/Headless、有网/无网场景。两个实际网络场景均使用向量0x50。Headless MSI-X真实RX通知丢失及授权SSH恢复回归1/1通过，耗时147.2秒。60秒持续通信期间四次内存采样均保持Total 523216KiB、Free 499024KiB、Allocated 9572KiB、Reserved 14620KiB，进程清单稳定。

下一实施单元复用已经过宿主单元测试及PIC实际中断风暴验收的DeviceIrqGuard，统一VirtIO-net MSI-X连续未认领消息和主上下文分发预算的处理规则。保持16次连续未认领及256次分发预算的既有阈值，不改变正常网络数据路径。实际MSI-X风暴验收仍需独立测试，不能以软件计数模拟替代硬件消息交付证据。

#### 统一IRQ风暴保护组件验收

VirtIO-net MSI-X已复用DeviceIrqGuard，保持16次连续未认领消息及256次主上下文分发预算限制。公共保护组件宿主C++17单元测试通过，启用-Werror，耗时4.9秒。正式AMD64内核编译、链接及Multiboot2检查通过，耗时8.5秒。

最新UEFI x64 MSI-X正常运行回归4/4通过，耗时42.3秒，覆盖Desktop/Headless、有网/无网场景。两个实际网络场景均使用向量0x50。当前仅验证公共保护逻辑及正常消息交付兼容性，尚未验证异常消息触发后的完整MSI-X停用及恢复路径。

#### Phase 2消息中断安全强化最终兼容性补充

ISR异常处理新增MSI-X Function Mask及RX通知抑制结果检查，失败时锁定irq_teardown_unconfirmed状态，防止后续停止操作误释放DMA。正式AMD64内核编译、链接及Multiboot2检查通过，耗时9.3秒。旧i386内核编译及链接通过，耗时10.9秒，生成258KiB内核；尚未执行i386实际启动验收。

最新Headless MSI-X真实RX通知丢失及授权SSH恢复专项1/1通过，耗时152.8秒。60秒持续通信、严格主机身份验证、Exec、PTY、错误用户及密钥拒绝、会话恢复均通过。四次物理内存采样保持Total 523216KiB、Free 499024KiB、Allocated 9572KiB、Reserved 14620KiB。

本地QEMU提供EDU、pci-testdev、NVMe及VirtIO-net设备，但尚未建立可控的VirtIO-net真实MSI-X风暴注入机制。当前公共风暴保护阈值已有单元测试证据，正常MSI-X交付、通知丢失恢复和停止确认丢失隔离已有独立运行证据。真实MSI-X风暴及普通MSI异常退休硬件专项必须继续作为未验证扩展项保留，不使用软件模拟结果替代硬件验收。

### Phase 2基础设施阶段验收结论（2026-12-25）

原始Phase 2基础交付范围已建立：独立PCI/MMIO/DMA/IRQ/Clock抽象、设备资源登记、共享VirtIO PCI Transport及SplitQueue、VirtIO-net、只读VirtIO-blk、可靠单调时间源、APIC/IOAPIC及CPU拓扑、设备发现与绑定分离、停止与DMA安全释放、受控Q35 PCIe设备变化及活动只读块设备移除。

普通PCI MSI累计10组实际QEMU运行通过，共320次消息交付；VirtIO-net单向量MSI-X、授权SSH及通知丢失恢复通过。正式默认策略仍为PIC/PIT和网络轮询，E1000兼容路径保留。

阶段基础功能验收完成，以下扩展能力继续单独跟踪，不视为已经实现：生产通用PCIe/ACPI热插拔、动态BAR分配、可信PCI IOAPIC路由、多向量MSI/MSI-X、真实MSI-X风暴注入、普通MSI异常退休硬件专项、IOMMU、网络/GPU运行期解绑、真实硬件及整机功耗验收、i386实际启动验收。SMP及通用事件等待继续归入Phase 5，磁盘写入及持久文件系统归入Phase 4。

### Phase 3实施启动：可信init、服务管理与进程权限

现有SSHService Manager已经具备部署配置、启停请求、网络就绪依赖、启动超时、监听确认、进程退出回收及失败状态。首个实施单元建立独立、固定容量、无动态内存依赖的通用Service Manager，由可信内核初始化并在Core Runtime主上下文驱动。SSH作为首个适配服务，保留现有配置安全、凭据一次性交付、监听授权、失败不自动无限重试及49/50号兼容syscall。

第二实施单元建立内核授予的进程权限能力，替换SSH管理syscall依赖GUI Application ID 6的授权方式。能力不得由用户Manifest、应用名称或用户态参数自行声明；必须与可信应用创建路径及进程生命周期绑定，进程回收时清除。随后建立统一管理ABI、本地串口CLI及管理客户端，分阶段迁移Network Manager、Logging、Identity和Watchdog。Phase 3当前为in_progress。

#### Phase 3.1：可信init及通用Service Manager基础验收（2026-12-25）

新增kernel/services/service_registry.h及service_manager.h/.cpp，采用固定8项容量、可信内核回调、启动期登记、登记封存及回调重入保护，不引入动态内存分配或额外周期中断。SSH作为ServiceId=1的首个服务，由可信init协调初始化，由Core Runtime主上下文统一轮询。保留SSH原有部署配置、凭据交付、启停请求、启动失败处理及独立专项Fixture。

验收结果：service-registry-test通过，包括非法登记拒绝、重复ID及名称拒绝、容量限制、封存、枚举、状态查询、控制请求、重入限制及轮询顺序。正式AMD64构建、无lwIP独立AMD64构建、旧i386编译链接均通过；无lwIP及i386实际启动尚未执行。

首次QEMU验收因使用早于当前内核的旧ISO而缺少新增init标记。通过内核strings、nm及镜像时间确认原因，重新构建独立验收镜像后，UEFI Desktop/Headless有网及无网四组全部通过，耗时61.7秒。镜像构建脚本新增可信init标记检查，运行时及SSH测试增加实际启动标记要求。

Desktop及Headless的VirtIO-net/APIC/MSI-X授权SSH回归均通过，测试总耗时240.8秒，每种运行模式配置30秒持续通信。Headless实际MSI-X向量0x50，收到32个硬件RX帧；物理内存两次采样均为Total 523216KiB、Free 499020KiB、Allocated 9572KiB、Reserved 14624KiB。认证、严格主机身份检查、错误用户及密钥拒绝、Exec、PTY及会话恢复保持正常。

Phase 3.1基础范围验收完成。当前ServiceRegistry为可信内核内部接口，不构成用户态授权边界。49/50号SSH管理syscall权限迁移、统一管理ABI及服务控制专项验收归入Phase 3.2。

#### Phase 3.2：进程权限可信授予边界

现有GUI管理权限依据GuiIPC::owns_application(pid,6)，但App ID来自用户应用Manifest，不能作为未来可扩展用户应用环境的权限凭据。普通应用必须默认无服务管理权限。应建立绑定实际可执行文件内容的可信启动策略、内核进程槽权限字段及回收时权限清除机制，避免通过伪造名称、路径、Manifest或App ID获得权限。当前启动信任边界仍为受信任内核与部署镜像，不宣称已实现Secure Boot、完整签名链或物理攻击防护。

#### Phase 3.2.1：可信可执行文件身份及进程权限验收（2026-12-25）

新增内核独立SHA-256、可信可执行文件摘要策略及进程槽CapabilityMask。ServiceInspect与ServiceControl分别授权。普通ELF及测试进程默认无权限，可信内核仅在首次用户态调度前授予权限；退出、故障、主动终止及资源回收均撤销权限。现有49/50号SSH管理syscall不再依据GUI App ID 6授权，ABI编号及28字节状态结构保持兼容。

正式构建先构建受信任Terminal.gapp，再生成与内核绑定的完整文件SHA-256摘要。应用启动时验证真实内容及大小，不根据文件名、路径或Manifest授予权限。此机制依赖受信任构建环境及不可变启动模块，不等同于Secure Boot、数字签名验证或完整身份认证系统。

SHA-256标准已知答案测试通过，可信文件身份及权限掩码测试通过，128个不同位置的单字节修改全部拒绝授权。正式AMD64及旧i386编译链接通过。独立AMD64 CPU Probe修复MSI IRQ链接依赖后实际运行通过，耗时1.4秒。Desktop/Headless有网及无网运行时四组通过，耗时50.2秒，确认实际CPL3调度、权限生命周期及资源回收。

正常Terminal经QEMU真实APIC PS/2输入启动，可信权限授予、49号状态查询、窗口绘制、退出及内存回收通过，耗时22.2秒。独立负向镜像保留Terminal文件名、App ID 6、Manifest、大小和指令内容，但修改一个ELF保留字节，导致完整文件SHA-256不匹配。实际QEMU启动后执行sshd status返回PermissionDenied，未出现权限授予标记，普通GUI功能和资源回收仍通过，耗时22.1秒。正式应用文件未被修改。

当前尚需完成50号启停控制的正向服务生命周期验收、统一服务管理ABI、共享管理客户端、审计、串口管理及后续基础服务迁移。Phase 3.2仍为in_progress。

#### Phase 3.2.2：兼容SSH服务控制接口验收

50号SSHServiceControl syscall已迁移至通用Service Manager，保留独立ServiceControl权限及原有参数检查。首次专项测试因宿主机进程清单表头字符串比较失败，尚未执行启停操作；修正字段解析后完整专项通过，耗时123.1秒。

实际QEMU Desktop/APIC/VirtIO-net环境中，可信Terminal通过真实PS/2输入执行sshd status、stop及start。确认停止后连续SSH连接失败、禁用期间不自动重启、重新启动后原主机身份验证及认证成功、旧SSH PID退休、新SSH进程启动、Terminal退出及资源回收。最终SSH PID为20。30秒持续通信回归通过，两次物理内存采样均为Total 523216KiB、Free 490920KiB、Allocated 17672KiB、Reserved 14624KiB。

49/50号兼容接口的授权及SSH生命周期基础验收完成。下一实施单元为通用服务管理ABI，随后迁移共享命令客户端、审计及串口管理。远程SSH普通会话仍不具备服务控制权限。

#### Phase 3.2.3：统一服务管理ABI及共享客户端验收

在保留AMD64 ABI版本0x00040000及49/50号兼容接口的基础上，新增51号ServiceEnumerate、52号ServiceInspect及53号ServiceControl。枚举和状态查询采用版本1的32字节固定长度结构，分别检查ServiceInspect和ServiceControl权限，拒绝非法参数及无效用户地址。通用管理接口不暴露SSH凭据。

新增SDK ServiceClient，共享service list、service status NAME、service start NAME及service stop NAME命令解析、状态格式化及传输接口。Terminal与SSH ShellSession复用客户端，权限仍由内核独立判定。宿主机service-client-test通过，覆盖命令解析、状态查询、启停请求、非法参数、权限拒绝及异常响应。

真实QEMU Desktop/APIC/VirtIO-net联合验收通过，耗时137.9秒。通过可信Terminal分别执行旧ssh管理接口及新通用服务管理接口，完成两轮实际停止、禁用保持、重新启动、进程替换及原主机身份验证。远程授权SSH会话执行service list/status/start/stop均被拒绝，普通SSH命令及PTY继续正常工作。最终SSH PID为21，30秒持续通信回归通过，两次内存采样均为Total 523216KiB、Free 490916KiB、Allocated 17676KiB、Reserved 14624KiB。

当前尚需完成通用ABI的授权调用参数边界专项、管理审计、显式授权的本地串口管理及后续基础服务迁移。Phase 3.2仍为in_progress。

#### Phase 3.2.4：管理审计及Headless本地串口管理验收（2026-12-25）

新增固定64项Service Audit环形缓冲区，记录序列号、单调毫秒时间、调用来源、操作类型、PID、完整64位服务ID或枚举索引及请求结果。覆盖49/50及51/52/53号管理syscall，支持缓冲区覆盖计数，不记录密钥、配置原文及用户内存地址。审计记录表示请求结果，不代表异步服务操作已经完成。当前审计仅驻留内存，不具备持久化、防篡改或完整外部日志输送能力。

新增Headless COM1管理客户端，复用ServiceClient，支持service list/status/start/stop及audit。默认禁止管理输入，仅在明确可信启动参数yuanxiangos.serial_management=local且运行模式为Headless时启用。重复、冲突及非法配置拒绝授权。串口管理依赖物理串口或受信任管理传输的访问控制，不是独立用户认证机制，不应直接暴露到不可信网络。采用128字节命令容量、32字节每轮接收预算、128字节每轮发送预算及8192字节固定输出缓冲，不新增动态内存、线程或周期中断。

Service Audit及Serial Management宿主机单元测试通过，正式AMD64构建链接通过。实际QEMU Headless/VirtIO-net串口管理专项3/3通过：明确启用114.2秒、默认禁用81.2秒、冲突拒绝82.7秒。明确启用时实际SSH停止、重启、原主机身份验证、PID替换、审计记录及远程权限拒绝均通过；默认禁用与冲突配置下串口命令未改变SSH服务状态，也未泄露审计记录。

明确启用专项配置30秒持续通信，两次物理内存采样均为Total 523216KiB、Free 498992KiB、Allocated 9576KiB、Reserved 14648KiB，最终SSH PID为19。三个专项均保留正常SSH认证、Exec、PTY及会话恢复。真实物理UART、串口错误注入、Desktop下明确local参数拒绝、授权syscall参数边界以及审计持久化仍须独立跟踪。

#### Phase 3.2.5：授权管理ABI参数边界验收

可信Terminal新增service abi-test诊断，覆盖25项枚举、状态查询及控制请求的边界条件，包括64位ID截断、非法结构长度、保留参数非零、未知服务、空地址、内核地址、地址溢出、只读代码页及非法控制值。所有非法控制请求均被拒绝，诊断前后SSH状态、启用标志及PID保持一致。

首次专项因QEMU QMP未接受字符'-'作为按键名称而中断，修正为minus键名后完整验收通过，耗时140.9秒。真实Desktop/APIC/VirtIO-net环境下，授权Ring3参数校验、兼容49/50号接口、通用51/52/53号接口、实际服务启停、旧进程退休、远程管理拒绝及Terminal资源回收全部通过。最终SSH PID为21，30秒持续通信回归通过，两次物理内存采样均为Total 523216KiB、Free 490892KiB、Allocated 17676KiB、Reserved 14648KiB。跨映射边界无部分写入已有UserMemory基础自检证据，但尚未执行该管理ABI的专项跨页测试。

下一实施单元为Network Manager、Logging、Identity及Watchdog基础服务。核心网络协议栈、时钟及调度等关键基础设施不得因普通服务启停请求被任意关闭。应区分可控制服务与只读基础设施状态，不使用虚假的Running状态代替实际就绪及健康检查。

#### Phase 3.2：Network Manager与服务依赖解析

新增固定容量服务依赖DAG，在封存阶段完成缺失依赖、自引用、重复依赖及循环依赖校验，并生成独立拓扑轮询顺序。校验失败时禁止激活全部服务，保留原始服务枚举顺序及SSH ServiceId=1兼容接口。依赖关系仅决定轮询顺序，不阻止依赖异常期间的服务清理与恢复；SSH启动条件继续由既有网络就绪检查保证。

Network Manager作为ServiceId=2，统一拥有AMD64运行时网络协议栈轮询入口，保留原有收包预算、DHCP、IRQ及轮询回退机制。网络状态依据真实网卡注册、协议栈初始化、链路和IPv4地址进行分类，不允许普通服务控制接口关闭或重新启动关键网络基础设施。

ServiceRegistry依赖图及Network Health宿主机单元测试均通过，默认AMD64构建链接通过。SeaBIOS E1000 Headless真实QEMU专项通过，耗时41.5秒：QMP实际链路关闭后Network服务进入Starting，SSH连接失败；恢复链路后Network服务返回Running，至少三次新建授权SSH连接成功。串口网络启停拒绝、SSH实际停机及新PID重启、权限审计、严格主机身份验证和交互PTY全部通过。该结果不代表已有TCP会话无损恢复或物理网卡热插拔能力。

首次VirtIO-net MSI-X与本地串口组合命令被测试程序参数校验拒绝，未启动QEMU，不计为运行验收失败。后续将串口链路专项与MSI-X兼容回归分开执行，保留原有参数互斥限制。

Network Manager补充实际运行验收：UEFI x64 VirtIO-net Headless链路关闭与恢复专项通过，耗时103.4秒。累计E1000及VirtIO-net真实链路专项2/2通过。独立UEFI x64 APIC/MSI-X授权SSH兼容回归Desktop及Headless 2/2通过，耗时158.6秒，两组均使用向量0x50并达到32个实际硬件RX帧的验收门槛。上述四组实际运行均通过远程管理拒绝、严格主机身份验证、共享ShellSession及交互PTY检查。MSI-X回归未同时注入链路关闭，不能将该结果视为MSI-X链路故障专项验收。

#### Phase 3.2：Logging基础服务实施进展

新增Logging ServiceId=3，将AMD64正式内核原4号日志syscall的串口写入迁移至独立Logging服务。保留用户内存验证、MaxLogBytes限制、同步部分写入返回值、ASCII可打印字符范围及单字节1000次串口轮询上限。未启用Service Manager的独立Probe保留原实现。

新增请求数、接收字节数、实际写入字节数、丢弃字节数、字符清理数及输出超时数统计，采用64位饱和计数，不额外保留用户日志正文或指针。服务状态依据实际UART写入结果更新，尚未观察到有效写入时保持Starting，写入失败时报告Failed，后续完整写入可恢复Running。普通管理接口不得启停Logging基础设施。

Logging策略单元测试与ServiceRegistry回归通过，正式AMD64构建及Multiboot2检查通过，耗时44.8秒。单元测试覆盖全部256种字节的清理规则、非法输入、部分写入、模拟输出超时及恢复、统计一致性和计数饱和。真实QEMU运行及管理接口状态验收尚待执行；当前未实现持久日志、通用内核日志迁移、日志分级或异步日志队列。

Logging及Identity实际运行补充验收：SeaBIOS E1000 Headless专项通过，耗时51.5秒。Ring 3通过真实4号syscall提交换行、回车、制表、ESC及DEL字符，宿主串口实际观察到清理后的A?????Z标记。Logging与Identity均可通过本地授权串口查询实际Running状态，启停请求均被拒绝，网络链路恢复、SSH重启及权限审计回归通过。

#### Phase 3.2：Identity与Watchdog基础服务

Identity ServiceId=4接管可信Terminal可执行文件身份校验入口，继续采用内核构建时绑定的文件大小及SHA-256摘要。启动时执行SHA-256 abc已知答案自检和可信摘要有效性检查，初始化失败时禁止授予管理能力，但保留本地状态诊断。采用需求驱动验证和饱和统计，不保留额外凭据或修改SSH公钥认证策略。SHA256及128处单字节修改负向单元测试通过，并行AMD64构建成功。

Watchdog ServiceId=5复用现有PIT IRQ及Core Runtime主循环进度检查点，连续500个实际PIT事件未观察到主循环进展时记录一次停滞，恢复后记录一次恢复事件。名义100Hz下阈值约5秒，不新增周期性中断，不执行自动重启，不修改原LAPIC失速回退策略。单元测试覆盖未启用状态、精确阈值、持续停滞去重、正常心跳、重复故障恢复及计数饱和，全部通过。正式AMD64构建和Multiboot2检查通过。该软件监测机制依赖既有PIT IRQ持续交付，不能检测所有中断完全丢失或代替物理硬件看门狗。

Identity及Watchdog联合补充验收：最新SeaBIOS E1000 Headless专项通过，耗时54.3秒，覆盖五项服务枚举、Watchdog实际PIT事件就绪状态、Logging/Identity/Watchdog启停拒绝、网络链路恢复、SSH停止及新PID重启、权限审计和认证回归。UEFI x64 Desktop Identity正负向实际运行验收2/2通过，各耗时21.9秒：正常可信Terminal获得管理能力；同尺寸且App ID不变的修改版Terminal被拒绝SSH管理权限。两组均通过真实APIC键盘鼠标、Terminal渲染、退出和资源回收。负向镜像独立打包，正式Terminal产物未修改。

当前Watchdog正常运行路径已通过QEMU验收，停滞阈值和恢复计数通过宿主机单元测试，尚未执行新主循环Watchdog的真实PIT停滞故障专项，不能将现有LAPIC故障回退测试直接视为该新增服务的故障验收。

#### Watchdog真实PIT停滞与恢复专项验收

独立WATCHDOG_FAULT_FIXTURE内核及Desktop/Headless专项镜像已成功构建。故障内核限定于build/watchdog-fault/x86_64，测试镜像限定于build/runtime-acceptance/watchdog-fault。运行故障专项同时要求编译宏及明确的yuanxiangos.watchdogfault=stall启动授权。

SeaBIOS PIC/PIT实际QEMU专项4/4通过，耗时64.4秒，覆盖Desktop及Headless各自有网和无网场景。测试主动暂停主上下文心跳，保持真实PIT中断交付，验证500事件停滞阈值、Failed状态、连续停滞不重复累计、恢复计数以及Running状态恢复。随后正常执行后台Ring3进程并回收资源。没有直接修改Watchdog计数器或模拟PIT事件。

首次打包因启动授权校验未识别GRUB的if multiboot2条件命令而拒绝，修复识别规则后正常通过。保留全部专项内核身份、输出路径和启动授权限制。下一步完成负向打包隔离测试及正式构建回归。当前并未实现硬件看门狗复位、全中断失效恢复或真实硬件验收。

Phase 3集中回归：正式AMD64并行构建及八个宿主机测试目标全部通过，包含ServiceRegistry、Network Health、Logging、SHA-256、可信应用身份、Watchdog、共享管理客户端、审计和串口管理策略，共九个测试程序。总耗时15.5秒。二进制检查确认正式内核不存在WATCHDOG-FAULT故障注入标记，独立故障内核包含真实PIT停滞检测及恢复验收标记。剩余专项为Watchdog打包负向隔离及最终兼容性回归，完成后关闭Phase 3基础实施单元。

#### Phase 3基础实施阶段验收完成（2026-12-25）

Watchdog负向打包隔离19/19通过，既有MSI及PCI变化打包策略分别11/11和9/9通过，共39项负向检查通过，耗时4.2秒。禁止打包请求均未生成非法ISO，既有合法Watchdog专项镜像SHA256保持不变。非lwIP AMD64、i386及独立AMD64 CPU Probe构建兼容回归通过，耗时16.9秒。

Phase 3基础实施范围完成：可信init协调器、固定容量Service Manager、依赖DAG、SSH生命周期管理、可信进程能力、49/50兼容接口、51/52/53通用管理ABI、共享管理客户端、显式授权Headless串口管理、有限容量审计，以及Network Manager、Logging、Identity、Watchdog四项基础服务。已完成对应宿主机单元测试及实际QEMU专项验收。

当前服务清单为SSH=1、Network=2、Logging=3、Identity=4、Watchdog=5。后四项属于不可任意启停的基础设施。当前实现仍为可信内核协调器，不代表独立Ring3 init、通用服务资源预算、通用重启退避策略、多用户身份数据库、持久日志、硬件看门狗或真实硬件验收已经完成。这些扩展能力继续在后续IPC、进程资源域、持久存储和硬件适配阶段实施。

### Phase 4实施记录

Phase 4进入in_progress。首个实施单元复用已有BlockDevice及VirtIO-blk读写、Flush和设备生命周期保护，新增只读分区识别及分区边界访问抽象。先完成MBR主分区与GPT结构、CRC32及容量边界校验，再建立VFS挂载、嵌入式只读FS后端及每进程文件描述符。所有实际磁盘验收仅使用独立临时RAW镜像，不读取或修改宿主物理磁盘及LattePanda现有Ubuntu eMMC。

#### Phase 4.1：只读MBR/GPT分区识别基础实现

新增partition_table.h/.cpp及partition_encoding.h，基于既有BlockDevice接口实现512字节逻辑扇区的只读分区识别。支持MBR四个主分区、保护性MBR、GPT主备头及表项CRC32、主备表内容一致性检查、最多128个GPT表项、原始分区索引保留、分区重叠及重复GUID拒绝、容量与整数溢出保护。扫描失败不发布部分结果，底层I/O错误准确传播。

分区相对读取接口限制访问范围，并重新检查父设备在线状态及容量。当前Table仅供可信内核使用，不是用户态授权对象，也不保证介质内容改变后的旧快照仍有效。后续VFS挂载需建立介质生命周期及分区句柄失效机制。

正式AMD64构建链接通过，耗时16.0秒；MBR/GPT宿主机单元测试通过，耗时4.4秒，包含CRC32标准向量、主备表损坏、越界、重复GUID、I/O超时、设备离线及恢复。模拟可写父设备上的全部扫描及读取操作均未调用write或flush。当前不支持扩展MBR逻辑分区、Hybrid MBR、非128字节GPT表项和自动修复。真实VirtIO-blk分区镜像验收尚待执行。

#### Phase 4.1：VirtIO-blk真实分区识别验收

SeaBIOS实际QEMU专项12/12通过，覆盖Desktop与Headless、有效MBR、有效GPT及主备GPT表项不一致的损坏镜像，以及宿主只读和可写介质。可写介质6/6通过，耗时25.6秒；只读介质6/6通过，耗时24.0秒。

有效分区均通过真实VirtIO-blk读取、分区首尾扇区数据校验及跨分区访问拒绝。损坏GPT均被拒绝，未发布部分分区信息。全部场景均通过后续后台Ring3进程执行及资源回收检查，临时4MiB RAW磁盘完整SHA256保持不变。

分区诊断通过明确的yuanxiangos.partition_probe启动参数启用，默认启动不执行专项扫描。当前验收证明SeaBIOS QEMU环境下只读分区识别与访问边界有效，不代表实际物理磁盘、分区写入、文件系统挂载或持久化能力已实现。

UEFI x64补充GPT实际运行验收Desktop及Headless 2/2通过，耗时115.6秒。累计分区真实QEMU验收14/14通过，全部临时RAW磁盘SHA256保持不变。Phase 4.1只读分区识别基础实施完成，进入Phase 4.2 VFS基础设施建设。

VFS首版采用固定容量挂载表、独立文件系统后端操作接口、路径边界匹配、挂载生命周期及文件引用保护。嵌入式只读FS作为根挂载后端，保留现有FS接口用于启动模块及可信ELF加载。新VFS不直接暴露FS::Entry地址给用户态。首阶段不在syscall中引入磁盘阻塞I/O，后续逐步建立每进程文件描述符和通用等待机制。

### Phase 4.2 VFS 基础设施阶段验收

- 已建立固定容量VFS核心：8个挂载槽、64个内核文件句柄、代际检查、最长完整路径前缀路由、嵌套挂载保护、打开引用保护、独立文件游标、最大4096字节单次读取。
- AMD64正式内核将既有嵌入式只读FS挂载为根文件系统，FileStat/FileList/FileRead（46/47/48）经VFS执行，保持现有SDK ABI及512字节用户态读取限制。可信ELF加载和独立进程Probe继续使用原FS路径。
- 正式AMD64内核及独立AMD64 Probe编译链接通过，宿主机vfs-test专项通过，覆盖路径边界、句柄失效、容量耗尽、后端异常、重入保护及挂载生命周期。
- 重新构建匹配PIC/PIT及runtime-probe参数的验收镜像后，SeaBIOS实际QEMU Desktop/Headless、有网卡/无网卡4/4通过，耗时40.3秒。四组日志均确认SYSTEM-QUERY CPL3验证和后台进程执行回收通过。此前单次验收失败由旧镜像残留yuanxiangos.irq=apic导致，未修改IRQ策略或放宽测试断言。
- 当前VFS仍为单BSP序列化、只读、固定容量基础实现，尚未提供每进程文件描述符、磁盘文件系统读写、持久化及SMP并发保护，不将本阶段验收等同于完整Phase 4完成。

VFS兼容回归补充验收：SeaBIOS Desktop/Headless授权SSH测试2/2通过，耗时56.8秒；UEFI x64 Desktop/APIC可信Terminal服务控制专项通过，耗时126.3秒。远程ls、共享ShellSession、SSH交互PTY、主机身份验证、未授权服务管理拒绝、服务停止重启及进程回收均通过。Phase 4.2基础VFS验收完成。

### Phase 4.3 每进程文件描述符

实施状态：in_progress。建立独立的进程文件描述符表，首版每进程最多8个打开文件，复用全局64个VFS句柄。新增只读open/read/seek/close syscall，不改变现有46/47/48无状态查询ABI及可信应用加载路径。文件描述符必须校验所属进程及代际，正常退出、异常退出及外部终止后统一回收。读取失败或用户缓冲区复制失败不得推进文件游标。暂不在syscall上下文执行磁盘阻塞I/O，不将全局挂载视图等同于容器mount namespace。

#### Phase 4.3 文件描述符阶段验收

新增descriptor_table.h/.cpp及SDK file_descriptor.h，54/55/56/57号syscall分别提供只读打开、顺序读取、绝对偏移定位和关闭。每进程最多8个描述符，全系统共享64个VFS句柄。描述符采用当前启动周期内不重复使用的正整数标识，进程私有表校验所有权，关闭后旧标识无效。单次用户读取最多512字节，完整复制至用户缓冲区成功后才提交游标。原ABI版本及46/47/48兼容接口保持不变。

宿主机VFS和描述符专项测试通过，耗时3.1秒，覆盖跨进程描述符拒绝、独立游标、未提交读取、容量限制、旧标识失效及批量关闭。实际SeaBIOS QEMU Desktop/Headless、有网卡/无网卡4/4通过，耗时45.1秒。每组日志均确认4次CPL3文件描述符验证、1次进程文件引用回收验证及1次后台执行回收验证。启动阶段两个用户进程各故意遗留2个描述符，内核确认回收前增加4个文件引用且回收后恢复基线。

当前正常退出回收已通过真实Ring3验证；跨进程所有权隔离已通过宿主机测试。故障退出、外部终止时实际持有描述符的专项验证仍需补充。当前不提供dup、继承、写入描述符、异步文件I/O、每进程挂载视图或SMP并发保护。

Phase 4.3补充生命周期验收完成：实际SeaBIOS QEMU四组运行测试4/4通过，耗时43.7秒。每组均确认真实CPL3打开文件后执行UD2异常退出，以及持有文件描述符时被内核主动终止。两种场景均验证回收前存在文件引用、回收后引用计数恢复基线、物理内存统计恢复基线及PID失效。正常退出、异常退出和外部终止三种文件资源回收路径均已获得实际运行证据。独立AMD64 Probe编译链接通过，耗时3.8秒。

### Phase 4.4 受控VirtIO-blk写入与Flush

实施状态：in_progress。复用现有BlockDevice写入及Flush接口，扩展VirtIO-blk请求类型和DMA描述符方向。正式默认构建继续强制只读。初次写入验收使用独立编译配置、独立镜像目录、明确启动授权及具有完整预置签名的临时RAW测试介质。仅允许指定测试数据区域写入，禁止修改分区元数据。验证宿主只读媒体拒绝、Flush特性协商、单扇区及多扇区写入、越界拒绝、设备复位后数据读取、重新启动后持久化及宿主完整磁盘内容比较。未提供持久文件系统前不开放用户态原始块写入syscall。

#### Phase 4.4 受控块写入与Flush实际验收

- 已实现VirtIO-blk READ/WRITE/FLUSH公共请求机制，严格区分DMA数据方向、描述符链及完成长度。保留设备身份检查、请求超时、复位确认和DMA隔离机制。
- 写入仅在独立BLOCK_WRITE_FIXTURE构建、明确启动授权、宿主可写介质、Flush特性协商成功、8192扇区容量及完整512字节介质签名全部满足时启用。允许写入LBA 4096至4127，单次最多8个扇区。正式默认构建仍然强制只读。
- 授权策略宿主机单元测试通过，耗时2.5秒，覆盖64种授权组合、签名逐字节损坏、重复及冲突启动参数、写入边界和整数溢出。
- SeaBIOS实际QEMU专项6/6通过，耗时18.5秒，覆盖Desktop/Headless、授权可写、宿主只读及损坏签名三种场景。UEFI x64授权写入补充专项2/2通过，耗时18.6秒。累计8组场景、12次虚拟机启动通过。
- 所有授权场景均完成单扇区及多扇区写入、Flush、设备复位重新绑定、第二次启动读取既有数据。宿主完整4MiB RAW逐字节比较通过，仅预期的10个扇区发生修改。拒绝授权场景全盘内容保持不变。
- 当前结果证明受控测试介质上的实际块写入及跨启动持久化能力，不代表通用生产磁盘写入、断电一致性、可写文件系统或真实硬件已经完成。正式只读回归及专项打包隔离负向测试继续执行。

Phase 4.4补充验收完成：块写入专项打包隔离20/20通过，耗时3.5秒；UEFI x64只读及损坏签名拒绝专项4/4通过，耗时19.3秒。累计BIOS/UEFI x64、Desktop/Headless、授权可写/只读/损坏签名共12/12场景、16次虚拟机启动通过。正式默认只读VirtIO-blk回归4/4通过，耗时10.3秒，全部RAW磁盘SHA256保持不变。受控块写入基础实施验收完成，生产内核仍保持只读。

### Phase 4.5 只读磁盘文件系统

实施状态：in_progress。首版实现FAT32只读后端，基于已验证分区范围读取，支持512字节扇区、合法BPB、FAT簇链、8.3短文件名、目录枚举及跨簇文件读取。暂不支持LFN、文件修改、自动修复及任意介质热替换。使用固定容量资源和明确I/O预算，拒绝损坏元数据、越界簇、循环簇链及不支持的布局。

为避免同步磁盘I/O进入Ring3 syscall上下文，首版磁盘文件系统仅在可信内核主上下文完成临时挂载及验收，测试结束后卸载。后续建立异步I/O、通用等待机制及介质代际保护后，才开放用户态磁盘文件访问。不得修改原嵌入式根文件系统的可信应用加载行为。

#### Phase 4.5 FAT32只读文件系统实际运行验收（2026-12-25）

已实现固定容量FAT32只读VFS后端，支持512字节扇区、BPB布局验证、ASCII 8.3短文件名、大小写不敏感查询、子目录枚举、碎片簇链读取、EOF及文件句柄生命周期。单卷最多128个节点，单文件最多4096个簇，每次目录扫描最多256个扇区，路径深度最多8层，每次操作最多16384次扇区读取。文件数据先完成有界簇链校验，再通过临时缓冲区提交读取结果。

现有串口日志确认SeaBIOS专项16/16及UEFI x64有效介质专项3/3均出现FAT32和后台进程回收通过标记。剩余UEFI x64 Headless宿主可写介质专项重新执行1/1通过，耗时76.1秒，并确认完整临时RAW SHA256保持不变。累计20组场景具有运行通过证据，覆盖Desktop/Headless、宿主只读及可写介质、有效FAT32、损坏BPB、循环簇链及FAT镜像不一致。其中损坏介质专项在SeaBIOS完成，未执行UEFI损坏介质组合。

当前FAT32仅在可信内核主上下文临时挂载，验收结束后卸载并恢复嵌入式根文件系统。正式Guest块设备仍强制只读，不开放磁盘文件系统用户态同步I/O。LFN、文件写入、自动修复、通用介质热替换及真实硬件验收尚未实现。

### Phase 4.6 介质生命周期与Storage Manager

实施状态：in_progress。当前BlockDevice在停止及重新绑定后保留原DeviceId，PartitionTable仅校验设备ID、在线状态及容量，无法区分重新绑定前后的同容量介质。FAT32虽能锁定已观察到的I/O故障，但不能保证检测两次访问之间完成的设备停止与重新绑定。VFS对于EOF和零长度读取还存在不调用后端的正常快速路径。

首先建立BlockDevice介质代际标识及PartitionTable快照有效性检查，显式detach后旧代际永久失效，重新绑定必须重新扫描分区。不允许代际回绕导致旧快照重新有效。随后增加FAT32及VFS挂载健康检查，确保根目录查询、普通文件读取、EOF、零长度读取和seek均不能绕过介质失效检查，同时允许关闭旧句柄及安全卸载。Storage Manager负责静态分区表和文件系统实例的所有权，保留失败挂载直至引用安全释放，不自动将旧句柄映射至新介质。保持单BSP序列化、默认只读及可信主上下文限制。

#### Phase 4.6 介质代际及Storage Manager基础实现进展

BlockDevice新增64位介质代际标识，显式detach时使旧代际失效，重复detach保持幂等，代际耗尽时永久退休该设备绑定槽，禁止回绕。PartitionTable记录扫描所属代际，扫描完成及分区读取时验证代际、在线状态和几何信息。FAT32新增介质健康检查，VFS通过可选后端健康回调覆盖缓存元数据、EOF、零长度读取及seek快速路径。失败卷仍允许关闭文件引用和安全卸载，不允许旧文件句柄访问重新绑定后的介质。

新增固定2个卷槽的Storage Manager，统一拥有分区表快照和FAT32卷实例，使用不重复的VolumeId标识。支持明确只读挂载、卸载、状态查询、枚举、失败挂载保留及试探挂载失败回滚。拒绝重复分区挂载、非法路径及根挂载覆盖。Core Runtime接入既有1000ms设备维护周期，不新增定时中断或后台线程。

宿主机partition-table-test、vfs-test及fat32-test联合测试通过，耗时4.5秒。独立BlockDevice单元测试通过，耗时2.4秒，覆盖重复detach及连续32次代际变更。Storage Manager联合测试通过，耗时3.8秒，覆盖失败回滚、引用保护、重新绑定后旧卷隔离、旧VolumeId及文件句柄失效、重新挂载后的数据完整性，以及32次循环挂载卸载。模拟测试介质完整内容保持不变，write/flush调用为零。

当前尚需验证真实VirtIO-blk设备停止及重新绑定期间的Storage Manager行为，补充固定卷槽容量、实际设备移除及资源回收验收。上述宿主机测试不代表真实PCIe热拔插已经通过验收，也不代表可检测所有未经驱动报告的物理介质变化。

#### Phase 4.6 真实VirtIO-blk停止与重新绑定专项验收

正式AMD64内核集成Storage Manager后编译、链接及Multiboot2检查通过，耗时16.3秒；新增生命周期专项诊断后再次构建通过，耗时8.7秒。

SeaBIOS实际QEMU专项4/4通过，耗时24.5秒，覆盖Desktop/Headless以及宿主只读和可写介质。每组执行3次真实VirtIO-blk停止与重新绑定，累计12次实际设备生命周期循环通过。全部场景均确认原DeviceId保持稳定、介质代际改变、旧文件句柄及EOF访问拒绝、空文件访问拒绝、失败卷保留、持有引用时拒绝卸载、关闭引用后安全卸载、重新扫描及挂载后的1300字节碎片文件数据完整性、DMA物理页统计恢复基线、嵌入式根文件系统恢复和后台Ring3进程执行回收。全部临时RAW磁盘SHA256保持不变。

当前结果证明真实虚拟控制器停止及重新绑定期间的文件系统代际隔离有效，尚不能替代活动文件系统挂载期间的PCIe设备实际移除验收。下一步执行UEFI x64兼容专项，并补充固定卷槽容量及受控Q35设备移除测试。

UEFI x64 Storage Manager补充实际运行专项4/4通过，耗时242.4秒。累计SeaBIOS及UEFI x64共8/8场景、24次真实VirtIO-blk停止与重新绑定循环通过。全部场景覆盖Desktop/Headless、宿主只读及可写介质，验证旧代际和句柄隔离、失败挂载引用保护、DMA回收、重新挂载数据完整性及临时RAW SHA256不变。

Storage Manager固定容量补充单元测试通过，耗时4.1秒。验证两个独立介质同时挂载、第三卷无I/O拒绝、重复挂载路径拒绝及回滚、失败卷继续占用槽位、一卷失效不影响另一卷正常读取、安全卸载后槽位复用及旧VolumeId永久失效。三个模拟介质内容均保持不变，write/flush调用为零。

#### Phase 4.6 活动FAT32挂载期间真实PCIe设备移除验收

独立PCI变化专项内核新增Storage Manager活动挂载诊断。首次编译因缺少partition_table.h直接依赖失败，补充头文件后编译、链接及Multiboot2检查通过，耗时14.7秒。专项镜像采用独立desktop-storage.iso和headless-storage.iso，明确要求yuanxiangos.storage_removal=1及runtime_probe启动授权。首次打包由既有文件名白名单正确拒绝，补充专用名称和启动授权校验、分离内核及应用构建OUT参数后，打包通过，耗时15.9秒。既有PCI打包负向隔离9/9通过，耗时1.4秒。

SeaBIOS Q35实际PCIe移除专项Desktop及Headless 2/2通过，耗时7.5秒。通过QMP device_del请求真实虚拟PCIe设备移除，在FAT32卷仍持有普通文件及空文件两个打开引用时完成控制器停止、DMA安全释放及旧引用隔离。随后完成插槽断电、PCI设备实际消失、稳定离线DeviceId保留、旧文件及VolumeId失效、失败挂载安全卸载及嵌入式根文件系统恢复。两组完整临时RAW SHA256保持不变。

该专项仅验证受控Q35正常移除流程，不代表任意活动DMA期间突然拔除设备、真实物理硬件热拔插或动态介质替换已经实现。测试期间禁止用户态调度，不能将该结果视为用户态异步磁盘I/O能力验收。

#### Phase 4.6 介质生命周期与Storage Manager基础验收完成（2026-12-25）

新增Storage Removal打包负向隔离15/15通过，耗时2.4秒，覆盖缺失、部分、重复、非法及冲突启动授权、正式内核、错误输出路径、错误文件名及专项冲突。全部拒绝操作未修改既有合法ISO。结合原PCI打包策略9/9，共24项负向检查通过。

正式默认AMD64内核重新编译、链接及Multiboot2检查通过，耗时8.2秒。PartitionTable、VFS、文件描述符、FAT32、Storage Manager宿主机测试及独立AMD64 CPU Probe构建回归通过，耗时2.9秒。最新正式内核SeaBIOS FAT32完整兼容回归16/16通过，耗时72.1秒，全部临时RAW SHA256保持不变。

Phase 4.6基础范围完成：64位介质代际、分区快照失效、VFS后端健康检查、失败卷引用保护、固定双卷Storage Manager、运行时设备维护接入、安全卸载及旧句柄隔离。实际VirtIO-blk停止重绑累计8/8场景、24次循环通过；受控Q35活动文件系统挂载期间PCIe设备移除2/2通过。固定容量和独立多介质隔离具有宿主机测试证据。尚不支持生产级任意介质替换、突然拔除时完整异步I/O恢复、多控制器动态绑定、用户态磁盘阻塞I/O及SMP并发挂载管理。

Phase 4仍处于in_progress，下一实施单元为持久文件系统及通用TTY/PTY。继续遵循默认磁盘只读、独立临时RAW介质验收、明确写入授权及后台服务优先原则。任何持久写入实现均需独立验证写入边界、Flush顺序、失败处理和重新启动后的数据一致性，不得直接扩大现有受控块写入权限。

### Phase 4.7 可写持久文件系统基础设施

实施状态：in_progress。原始架构未指定ext4、FAT32写入或其他固定磁盘格式。结合低功耗服务器定位，首先建立独立、固定容量、双副本事务提交的持久文件存储基础组件，优先服务系统配置和有限容量日志，再逐步扩展通用可写文件系统。该组件不冒充ext4或完整POSIX文件系统，不改变现有FAT32只读实现，也不确定最终通用文件系统格式。

首个实施单元复用Phase 4.4已有授权写入窗口LBA 4096–4127，不扩大写入范围。32个扇区划分为两个16扇区事务槽，每槽包含1个提交头及15个数据扇区。采用显式小端编码、格式版本、64位提交序列、有效数据长度、数据CRC32及头部CRC32。初次初始化必须显式执行，不得在识别失败时自动格式化。

更新操作不得覆盖当前有效副本。先清除目标槽提交头并Flush，再写入完整数据并Flush，最后写入新提交头并Flush。只有最终Flush成功后才能向调用者确认提交完成。任何写入或Flush失败均锁定当前实例，要求重新打开并重新验证两个副本后才能继续。恢复时选择序列号最大的完整有效副本；I/O错误与内容校验失败必须区分，禁止因无法读取较新副本而静默回退。序列号耗尽时拒绝继续写入。

首轮验收使用宿主机模拟块设备，覆盖每个写入和Flush边界的失败、部分扇区写入、损坏提交头、损坏数据、旧代际拒绝、缓存丢失及重新打开恢复。随后在独立QEMU临时RAW测试介质验证真实VirtIO-blk事务与跨启动持久化。正式默认内核保持磁盘只读。双副本协议仅在指定设备Flush语义和故障模型下提供一致性，不宣称已获得真实断电安全保证。

#### Phase 4.7.1 双副本持久事务存储基础实现

新增persistent_layout.h及persistent_store.h/.cpp，采用两个16扇区事务槽，单次有效载荷最大7680字节。支持显式空白区域初始化、完整提交、只读打开、缓存读取、独占所有权、介质代际检查及失败实例恢复。每次提交执行17次单扇区写入和3次Flush，最终Flush成功后才发布内存状态。现有写入范围及完整介质签名授权保持不变。

宿主机persistent-store-test通过，耗时4.8秒，启用C++17及-Werror。覆盖512处提交头单字节损坏、20个写入及Flush边界和3种故障模型共60/60组恢复场景、旧副本完整性、区域外数据不变、不可读候选拒绝、重复序列拒绝、序列耗尽、只读介质、无Flush能力及签名授权。模拟掉电后恢复结果为完整旧提交或完整新提交，不发布混合数据。上述结果仅为宿主机模拟故障模型验证，实际QEMU持久化及异常中断专项尚待执行。

#### Phase 4.7.1 真实VirtIO-blk持久事务验收进展

正式默认AMD64内核集成持久事务组件后编译链接通过，耗时16.4秒。独立BLOCK_WRITE_FIXTURE内核新增事务初始化、更新、恢复专项诊断，编译链接通过，耗时19.0秒。新增三个独立启动阶段，事务专项和原始块写入专项互斥，保持既有LBA 4096–4127写入窗口及完整介质签名授权。

Desktop及Headless各三个阶段的六个独立BIOS/UEFI混合验收镜像构建成功，耗时387.7秒。SeaBIOS实际QEMU专项6/6通过，累计10次虚拟机启动，总耗时20.0秒。授权场景完成初始化、序列2提交、设备停止重绑恢复、第二次启动读取旧事务、序列3更新及第三次启动只读恢复。每次启动后均通过独立宿主编码器生成的完整4MiB RAW预期内容逐字节比较。宿主只读及损坏签名场景均拒绝写入，完整磁盘内容保持不变。

当前已获得正常Flush提交、真实VirtIO-blk停止重绑及跨启动持久化证据。尚未执行UEFI补充验收、事务专项打包负向隔离及真实虚拟机提交中途异常终止测试，不将正常重启恢复等同于实际断电一致性验收。

UEFI x64持久事务补充专项6/6通过，耗时42.1秒。累计SeaBIOS及UEFI x64共12/12场景、20次虚拟机启动通过，所有授权场景均完成跨三次启动的事务初始化、更新与恢复，全部临时RAW磁盘逐字节比较通过。原受控块写入打包负向隔离20/20通过，耗时3.3秒。

持久事务专项打包负向隔离20/20通过，耗时4.6秒。验证缺失、部分、重复、非法及阶段不匹配的启动授权，以及与块设备、分区、FAT32、设备移除、PCI和Watchdog专项的冲突隔离。正式内核及非专用输出路径均被拒绝，六个持久事务验收镜像及两个原块写入验收镜像SHA256保持不变。累计原块写入及持久事务打包负向测试40/40通过。Watchdog冲突由既有策略提前拒绝，仅修正测试预期错误信息，未放宽任何授权规则。

#### Phase 4.7.1 持久事务异常终止验收

在独立YUANXIANGOS_BLOCK_WRITE_FIXTURE内核中增加三个成功Flush屏障之后的验收观察钩子，正式默认内核不编译该钩子。新增interrupt1、interrupt2、interrupt3及verify-previous四种明确授权的专项启动模式。仅在正确恢复序列2并满足既有介质写入授权条件后，才允许注册中断钩子。序列3提交达到指定屏障后，Guest关闭中断并停止执行，由宿主终止本次QEMU进程，随后使用独立恢复镜像重新启动。

Desktop及Headless共八个异常终止与恢复专项BIOS/UEFI混合镜像构建成功，耗时509.5秒。SeaBIOS专项6/6通过，共18次虚拟机启动，耗时30.8秒。屏障1完成旧提交头失效及Flush后恢复序列2；屏障2完成新载荷及Flush后仍恢复序列2；屏障3完成新提交头及Flush后恢复序列3，即使尚未更新内存事务状态。全部场景逐字节验证完整4MiB临时RAW磁盘，恢复启动没有修改磁盘内容。

首次测试因共享启动辅助函数等待Guest停止后无法出现的后台执行完成标记而超时。现仅对明确指定的异常终止镜像及对应屏障取消该标记等待，并禁止出现该标记；正常初始化、恢复及其他验收仍要求完整运行时成功条件。未修改事务提交算法或放宽介质写入授权。

本专项证明QEMU进程在三个已成功完成的Flush边界被终止后的恢复正确性，不等同于真实硬件突然断电、设备违反Flush契约或任意扇区写入中途撕裂的实际验收。生产默认只读策略保持不变。

UEFI x64异常终止专项6/6通过，18次虚拟机启动耗时70.9秒。累计SeaBIOS及UEFI x64异常终止专项12/12通过，共36次虚拟机启动，全部磁盘逐字节比较通过。正常持久事务SeaBIOS回归6/6通过，耗时19.5秒；默认AMD64内核重新编译链接通过，耗时10.1秒；原持久事务打包负向隔离回归20/20通过，耗时4.9秒。

Phase 4.7.1双槽持久事务基础及已完成Flush边界恢复专项通过验收。下一步Phase 4.7.2在该事务基础上实现有界持久文件命名空间、文件元数据、容量管理及原子文件更新，逐步提供配置和日志持久化能力。继续保持正式默认块设备只读及真实物理磁盘保护策略，不将专项事务存储视为通用生产文件系统。

正式默认AMD64内核符号表检查通过，不包含set_barrier_hook、interrupt_after_flush、interrupt_barrier或PersistentProbe专项符号。

#### Phase 4.7.2 有界持久文件层

实施状态：in_progress。首先在已验收的双槽事务存储之上实现独立、固定容量、版本化的文件目录编码及完整快照更新机制。不改变现有VFS只读接口和块设备授权策略。

第一版采用单层文件命名空间，最多16个文件，文件名最长31字节，允许ASCII字母、数字、点、下划线及连字符，拒绝空名称、点目录和路径分隔符。事务载荷上限7680字节，使用16字节目录头及每文件48字节元数据，剩余空间用于紧凑排列的文件内容。所有整数显式小端编码，禁止直接持久化C++结构体。支持空文件、查找、枚举、读取、完整替换、追加及删除，单次修改作为一个完整事务提交。容量不足、重复名称、非法偏移、未知版本或损坏目录均必须安全拒绝，不自动格式化已有数据。

目录更新先构建独立候选快照，通过结构完整性验证后调用Persistent::commit；只有事务成功才发布新目录。设备代次失效及提交失败时禁止继续使用旧缓存，必须重新打开并验证持久目录。第一版仅供可信串行内核上下文及专项测试使用，暂不提供用户态写入syscall、通用目录树、POSIX权限或生产磁盘写入。

Phase 4.7.2第一版目录编码及文件操作组件已完成初步实现：persistent_files_layout.h、persistent_files.h、persistent_files.cpp，并纳入AMD64默认构建。支持规范化目录编码、逐文件CRC32校验、重复名称拒绝、连续数据区边界验证、显式空卷初始化、文件查询与枚举、容量统计、偏移读取、完整替换、追加及删除。所有修改通过独立候选快照进行完整事务提交，缓存仅在成功提交后更新，读取及元数据查询均检查底层介质代次。默认AMD64内核首次编译链接通过，耗时18.7秒。尚未完成文件层宿主单元测试、故障注入及真实VirtIO-blk跨启动验收，不能据编译成功认定文件层功能已经通过验收。

有界持久文件层宿主验收通过。使用C++17、-O2、-Wall、-Wextra及-Werror编译独立persistent-files-test，耗时5.2秒，无编译诊断；测试执行耗时0.7秒。目录规范编码、名称合法性、重复名称拒绝、CRC校验、截断拒绝、独占所有权、文件增删改查、追加、EOF、重新打开、16文件限制、精确容量耗尽及空间回收全部通过。设备代次失效后拒绝访问旧缓存，重新打开后恢复正确文件。完整替换、追加及删除三种修改操作分别覆盖20个写入/Flush边界和3种故障模型，共180/180通过。损坏目录、只读介质、非法签名和缺少Flush能力的拒绝测试通过。上述结果属于宿主模拟块设备验收，下一步执行真实VirtIO-blk文件级跨启动验收。

文件级真实VirtIO-blk专项内核编译链接通过，耗时18.9秒。新增files-initialize、files-update及files-verify三个互斥授权阶段，Desktop及Headless共六个独立BIOS/UEFI混合镜像构建成功，耗时367.3秒。

SeaBIOS文件级持久化实际QEMU专项6/6通过，共10次虚拟机启动，耗时17.8秒。授权场景完成配置文件及日志文件创建、空文件创建、序列5提交、设备停止重绑、第二次启动恢复旧文件、配置完整替换、日志追加、空文件删除、序列8提交及第三次启动只读恢复。独立Python目录编码器和事务编码器计算两个槽位的预期内容，每阶段完整4MiB RAW磁盘逐字节比较通过。宿主只读及非法介质签名场景拒绝写入，磁盘全部内容保持不变。当前未开放生产磁盘写入或用户态文件写入接口。

UEFI x64文件级持久化补充验收6/6通过，耗时40.8秒。累计SeaBIOS及UEFI x64文件级专项12/12通过，共20次虚拟机启动，全部完整RAW磁盘逐字节比较通过。既有持久事务打包负向隔离回归20/20通过，耗时4.6秒。Phase 4.7.2有界持久文件组件的基础文件操作、宿主故障恢复及真实VirtIO-blk跨启动恢复通过验收。

#### Phase 4.7.3 持久配置与日志服务适配

实施状态：in_progress。复用有界持久文件组件，为可信内核服务提供明确绑定、版本化配置读取与更新、有限容量日志保存和恢复机制。持久化必须作为可选能力，未绑定介质、只读介质、容量不足或设备异常不得阻塞基本后台服务运行。保持现有SSH可信配置及私钥保护边界，不将host_seed、认证密钥或其他敏感配置写入公开文件命名空间。日志采用有界缓冲和受控批量提交，禁止每条日志直接触发完整磁盘事务，避免在低功耗设备及eMMC上形成不必要的写放大。默认启动不创建持久卷，不自动格式化任何磁盘。

持久配置及日志适配组件persistent_state.h/.cpp已实现并纳入AMD64默认构建，编译链接通过，耗时18.4秒。配置采用20字节版本化小端编码，默认禁用日志持久化；日志待提交缓冲上限2048字节，历史容量可配置为512至2048字节，批量阈值512字节，低流量等待时间30秒，相邻日志提交最短间隔5秒。绑定不写盘，配置更新和日志保存通过已验证的持久文件事务实现。介质代次变化、外部快照修改及不确定提交结果均要求显式恢复，不自动重试。

独立persistent-state-test使用C++17及-Werror编译通过，耗时4.0秒；宿主执行耗时0.6秒，配置编码、默认禁用、日志净化、批量提交、容量限制、历史恢复、配置更新、禁用日志、陈旧介质拒绝、不确定提交恢复、只读策略和损坏数据拒绝全部通过。当前组件尚未接入实际Logging服务运行时入口，后续需要验证明确绑定及可信日志采集，不改变原用户日志串口输出语义。

Logging服务已接入可选持久状态适配接口，默认AMD64内核编译链接通过，耗时10.9秒。持久日志入口仅接受RuntimeReady、StorageAttached、NetworkReady及NetworkUnavailable四种固定非敏感事件，不保存任意用户日志。未绑定介质时原Logging::poll不增加时钟读取或磁盘I/O；持久化失败不改变原串口日志服务健康状态。正在实施真实VirtIO-blk服务状态跨启动专项，验证配置恢复、日志批量提交及明确绑定生命周期。

持久配置及日志服务专项内核编译链接通过，耗时17.8秒。新增state-initialize、state-update及state-verify三个互斥授权阶段，Desktop及Headless共六个独立BIOS/UEFI混合镜像构建成功，耗时377.3秒。

SeaBIOS持久服务状态实际QEMU专项6/6通过，共10次虚拟机启动，耗时17.4秒。通过实际Logging服务接口验证默认禁用、显式绑定、固定非敏感事件采集、模拟时间条件下的批量提交、日志容量配置由1024字节更新为512字节、序列4至序列6跨启动恢复、真实VirtIO-blk停止重绑、介质代次失效及显式重新绑定。独立Python配置、目录及事务编码器计算预期槽位内容，每阶段完整4MiB RAW磁盘逐字节比较通过。宿主只读及非法签名场景拒绝写入，磁盘全部内容保持不变。

当前专项验证的是实际存储设备及Logging接口与可控时间输入下的提交策略，尚未验证真实运行时30秒定时批量提交以及长期服务负载下的磁盘写入延迟。默认系统仍未自动绑定持久介质，未开放生产磁盘写入，任意用户日志及SSH敏感配置不进入持久日志文件。

UEFI x64持久服务状态补充验收6/6通过，耗时40.2秒。累计SeaBIOS及UEFI x64专项12/12通过，共20次虚拟机启动，全部完整RAW磁盘逐字节比较通过。持久事务打包负向隔离回归20/20通过，耗时4.7秒。Phase 4.7.3持久配置及日志服务适配组件的宿主测试、真实VirtIO-blk提交及跨启动恢复通过专项验收。生产介质自动绑定、真实定时提交和长期负载验收仍需独立跟踪。

#### Phase 4.8 VFS页缓存与一致性

实施状态：in_progress。优先实现适用于低内存服务器的固定容量只读文件页缓存。缓存键包含挂载生命周期、后端节点标识及文件页偏移，必须在命中缓存前执行后端健康检查，确保设备移除、代次变化和挂载失效时不返回陈旧数据。第一版采用4096字节页、固定数量缓存槽及确定性替换策略，不进行预读、不引入独立定时器、不在中断上下文执行I/O。仅允许明确声明内容在挂载生命周期内不可变的后端使用缓存，暂不缓存可变持久文件组件，不引入脏页或异步写回。保留现有EOF、部分读取及错误传播语义。后续再实现每进程文件视图及挂载隔离基础。

Phase 4.8第一版只读页缓存已完成初步集成，新增page_cache.h，并扩展VFS后端显式不可变缓存能力及缓存统计接口。固定16个4096字节数据页，数据区容量64KiB，另含有限元数据及两个4096字节暂存缓冲区。缓存键包含挂载ID、节点标识、文件大小和页偏移，采用确定性轮转替换。挂载卸载及后端健康检查失败时清除相关缓存页。跨页读取先暂存完整结果；短页填充不缓存，必要时回退至原始请求范围；DeviceFailed不得通过回退读取掩盖。当前仅FAT32后端显式启用，嵌入式内存文件系统及可变持久文件组件不使用此缓存。默认AMD64内核首次编译链接通过，耗时11.0秒。尚未执行页缓存专项宿主测试和真实QEMU回归，暂不标记本实施单元验收完成。

VFS页缓存宿主专项全部通过：显式启用与默认直读、共享缓存命中、跨页读取、独立文件游标、节点身份隔离、EOF、固定16页容量、确定性替换、显式失效、短读回退、请求范围外错误隔离、超量返回拒绝、介质失效及卸载重挂载隔离。原VFS及进程描述符宿主回归通过。

首次FAT32回归发现页填充失败后，健康复查可能将首次IoError覆盖为DeviceFailed。已修复为保留首次后端错误，同时清除相关缓存并禁止继续访问失败介质；后续请求仍通过健康检查返回DeviceFailed。未修改原失败断言。修复后FAT32及Storage Manager完整宿主回归通过，耗时0.8秒，包括损坏FAT链拒绝、介质代次隔离、32次挂载循环及多卷容量管理；页缓存专项重新编译执行通过，耗时0.8秒。下一步执行真实VirtIO-blk缓存命中及设备重绑专项。

Phase 4.8真实VirtIO-blk页缓存诊断已集成到既有FAT32专项，默认AMD64内核重新编译链接通过，耗时7.3秒。有效文件场景强制验证首次读取产生一次页填充及一次未命中，随后两次读取产生缓存命中；设备生命周期场景强制验证停止重绑前缓存命中、介质代次变化后旧缓存失效、新挂载重新填充及卸载后缓存占用恢复基线。

SeaBIOS FAT32完整回归16/16通过，耗时70.9秒；设备生命周期专项4/4通过，耗时22.0秒，共12轮真实VirtIO-blk停止重绑。Desktop与Headless、宿主只读与宿主可写介质场景全部通过，原有损坏文件系统拒绝、陈旧句柄隔离及DMA回收断言保持有效，完整RAW磁盘SHA256均保持不变。尚待UEFI x64补充验收。

UEFI x64 FAT32完整回归16/16通过，耗时712.0秒；设备生命周期专项4/4通过，耗时195.5秒。累计SeaBIOS及UEFI x64完整FAT32回归32/32、设备生命周期专项8/8通过，共24轮真实设备停止重绑。全部场景完整RAW磁盘SHA256保持不变。Phase 4.8固定容量只读页缓存及介质生命周期一致性通过专项验收。可变文件缓存、脏页写回、内存映射文件及外部介质并发修改检测不属于本次已验收能力。

### Phase 4.9 每进程文件视图基础

实施状态：in_progress。复用每进程独立DescriptorTable及VFS路径规范化机制，实现可信内核配置的受限根目录视图。默认零初始化视图保持现有全局根目录兼容性。受限视图将用户绝对路径解析到指定根目录下，拒绝点目录、父目录遍历、非法分隔符及路径长度溢出。视图配置仅允许在没有打开文件描述符时修改，禁止用户态自行扩大访问范围。同步审查文件读取、元数据查询和目录枚举入口，防止仅限制open而遗漏其他路径访问接口。本阶段不宣称完整独立mount namespace、权限模型或容器隔离已经完成。

每进程文件视图基础已集成到DescriptorTable及AMD64进程管理器。新增file_view.h，统一open、stat、read_path及list四类用户文件访问入口的受限根路径解析。可信内核仅允许Ready且尚未执行过的进程配置根视图，存在打开描述符时拒绝修改，进程资源回收时清除描述符及视图。默认零初始化保持全局根目录行为。默认AMD64内核编译链接通过，耗时11.6秒；原VFS与进程描述符宿主回归通过。独立file-view-test使用C++17及-Werror编译通过，耗时3.5秒，执行耗时0.8秒。受限根解析、嵌套挂载、路径遍历拒绝、组合路径长度限制、非法根拒绝、跨进程描述符隔离及可信重新配置测试全部通过。尚待真实Ring 3用户态syscall专项验收。当前仅提供路径前缀约束，不提供独立挂载命名空间或完整容器安全边界。

每进程文件视图真实CPL3测试已集成到user_probe_test.cpp，使用file_view_probe.h生成独立AMD64用户程序。覆盖FileStat、FileList、FileRead、FileDescriptorOpen及FileDescriptorRead五种实际syscall，验证/Documents受限根视图、默认全局根视图、父目录遍历拒绝、首次执行后禁止重新配置及退出后资源回收。

验收期间发现两处测试程序缺陷：其一，create_test_process将用户镜像映射为只读，原测试错误地将syscall输出缓冲区放在镜像内，现迁移到私有可写用户栈；其二，兼容文件查询ABI将非法路径映射为NotFound(-2)，而FileDescriptorOpen保留InvalidArgument(-22)。现分别验证准确错误码，未修改内核权限检查、路径限制或既有ABI。最新默认AMD64内核编译链接通过，耗时9.2秒。此前失败的Desktop SeaBIOS宿主只读介质场景重新验收1/1通过，耗时11.1秒，实际Ring3隔离成功标记及完整系统启动条件全部满足，RAW磁盘SHA256保持不变。后续继续完成双固件及双运行模式验收矩阵。

Phase 4.9真实Ring3文件视图最终验收通过：SeaBIOS 4/4，耗时23.4秒；UEFI x64 4/4，耗时230.4秒。累计8/8独立矩阵场景通过，覆盖Desktop、Headless及宿主只读/可写介质，共16个受限或默认视图测试进程。详细串口证据显示受限程序848字节、默认程序793字节，两个进程均正常退出、退出码0、异常向量0、调度2次、主动让出成功。文件路径隔离、执行后禁止重新配置、进程回收、原FAT32页缓存及后台运行条件全部满足，完整RAW磁盘SHA256保持不变。

Phase 4.7至4.9基础实施单元通过各自限定范围的专项验收。剩余生产通用可写文件系统、真实物理介质适配、可变文件页缓存及写回、完整独立挂载命名空间继续跟踪，不视为已经实现。

### Phase 4.10 通用TTY/PTY基础设施

实施状态：in_progress。先梳理现有Pacific Terminal、SSH交互会话、串口管理及进程输入输出机制，建立与图形界面和网络传输解耦的有界终端对象。优先实现独立会话、双向缓冲、部分读写、非阻塞语义、端点关闭及进程资源回收。后续逐步接入本地及远程终端，不破坏现有Terminal和SSH正常运行，不提前引入未经验证的POSIX终端兼容声明。

#### Phase 4.10.1 有界双向终端对象

现有Pacific Terminal与SSH终端共享用户态Shell命令会话，但SSH协议中的PTY请求支持并不等于内核通用PTY设备。新增独立内核TTY/PTY对象层，第一版采用固定8个会话，每会话两个2048字节FIFO，分别承载主端到从端输入及从端到主端输出，总数据缓冲预算32KiB。采用非阻塞部分读写、明确EOF与WouldBlock区分、双端独立关闭、进程所有权验证、不可复用的端点令牌以及退出/故障回收。关闭一端后，另一端仍可读取已经排队的数据，耗尽后返回EOF；向已关闭对端写入必须失败。两端均关闭后释放会话并清除缓冲内容。终端尺寸采用有界行列属性，由主端设置、从端读取。

第一版提供可信内核创建及授权的原始字节流终端基础，不立即迁移现有SSH协议状态机或Pacific绘制逻辑。保持现有Shell编辑、历史记录、SSH窗口信用及网络传输边界。先通过宿主测试验证双向FIFO顺序、环绕、容量耗尽、部分传输、关闭语义、并发会话隔离及陈旧令牌拒绝，再接入AMD64进程资源回收及有界用户态syscall。POSIX termios、终端信号、作业控制、前台进程组和阻塞事件等待不属于第一版已经实现的能力，通用事件等待继续与Phase 5衔接。

#### Phase 4.10.1：有界 TTY/PTY 内核对象层

- 新增 `kernel/process/tty_queue.h`、`tty.h`、`tty.cpp`，并纳入 AMD64 默认内核构建。
- 固定 8 个会话，每会话双向独立 2048 字节 FIFO，单次传输上限 512 字节，每个所有者最多持有 8 个端点。端点令牌单调递增，不复用失效令牌。
- 支持双向通信、部分读写、背压、事务式 peek/consume、所有者权限校验、终端尺寸变更、关闭后剩余数据读取、EOF 和资源回收。
- 默认 AMD64 内核编译、链接及 Multiboot2 检查通过，耗时 16.9 秒。
- `tests/x86_64/tty_test.cpp` 使用实际内核对象实现进行宿主测试，C++17 `-Wall -Wextra -Werror` 编译通过，7 组专项测试全部通过，最终活动会话、端点及缓冲字节均为 0。
- 当前仅完成内核对象层验收，尚未完成进程退出自动回收、Ring3 syscall、实际终端应用接入及 QEMU 集成验收。不代表已具备完整 POSIX PTY、termios、作业控制或阻塞式终端 I/O 能力。

#### Phase 4.10.2：TTY 用户态 ABI 与进程生命周期验收

- 新增 AMD64 syscall 58–62：TtyRead、TtyWrite、TtyInspect、TtyResize、TtyClose，保留已有 syscall 编号及行为。
- SDK `yuanxiangos/tty.h` 提供固定 40 字节 EndpointInfo ABI 和非阻塞读写封装。系统调用从当前进程获取所有者身份，不允许用户指定其他 PID 或任意创建端点。
- `Manager::configure_tty_endpoint` 仅允许可信内核在首次调度前传入属于目标进程的端点，通过 AMD64 RDI 传递启动参数。
- 用户态读取采用 peek、copy_to_user、consume 顺序；非法目标地址不消费数据。写入先完成 copy_from_user，避免非法源地址修改队列。64 位参数在转换前检查边界。
- 正常退出、用户态异常、主管终止立即关闭所属端点，最终 reap 再执行幂等清理。对端可以在 reap 前读取剩余输出并观察 EOF。
- 默认 AMD64 编译、链接及 Multiboot2 检查通过，完整 Ring3 验收版本构建耗时 16.6 秒。
- 混合启动专项镜像构建通过，耗时 132.1 秒。QEMU BIOS 4/4 通过（38.5 秒），UEFI x64 4/4 通过（47.0 秒），覆盖 Desktop/Headless 与有网/无网组合。
- 八个场景均强制验证六项 TTY 标记：双向数据与用户内存安全、外部端点拒绝、正常退出清理、异常退出清理、主管终止清理、ABI 与生命周期综合验收。
- 下一步为实际 Pacific Terminal 与 SSH 会话接入策略。当前通过的是内核对象及 Ring3 ABI 验收，尚未证明真实应用使用通用 PTY，也未实现 POSIX termios、信号、作业控制或阻塞等待。

#### Phase 4.10.3：通用 PTY 应用接入设计（实施中）

- 保留 Pacific Terminal 的窗口、绘制、编辑历史及本地管理权限；保留 SSH 的认证、加密传输、channel window、8192 字节待发送队列和终端编辑行为。
- 通用 PTY 应当承担前端与独立 Shell 工作进程之间的实际双向数据传输，不采用同一进程内无实际隔离价值的端点环回作为验收依据。
- 工作进程使用独立地址空间与 Shell::Session 状态，拥有自己的 slave 端点。前端持有 master 端点，负责交互编辑、展示与协议适配。远程工作进程不得继承本地管理能力。
- 由于现有 ELF 创建接口要求内核主上下文且不存在正在运行的用户进程，启动请求需要由可信内核主循环执行，不能直接在用户态系统调用中嵌套启动。
- 终端等待必须保持有界并避免持续空轮询；工作进程需要随前端退出或断开完成回收。当前 SSH 服务仍采用串行认证会话模型，本阶段不将其描述为并发多客户端服务。

#### Phase 4.10.3a：TTY 有界阻塞等待验收

- 新增 syscall 63 TtyWait，支持 Readable、Writable、Hangup 事件，零超时非阻塞查询，最长等待 30000 ticks（100 Hz 下为 300 秒）。
- 使用独立 StopReason::TtyWait，调度器在选择 Ready 进程前检查等待条件，不增加设备 IRQ 回调、周期中断或后台忙轮询线程。
- Ring3 专项验证空队列等待、满队列背压、数据到达恢复、空间释放恢复、无事件期间不重复调度、真实时钟超时、对端关闭唤醒及 EOF。
- 启动自检中的超时测试使用独立 CPL3 忙循环测试进程触发已有硬件定时器抢占，不依赖启动阶段内核上下文的中断使能状态，不模拟时钟。
- 最新混合镜像构建通过（156.8 秒）；BIOS 4/4 通过（42.7 秒）；UEFI x64 4/4 通过（53.2 秒）。所有此前 TTY ABI、进程生命周期及运行时验收条件保持有效。
- 此处仅完成工作进程所需的等待基础设施，独立 ShellWorker 和实际前端接入仍在实施中。

#### Phase 4.10.3b：独立 ShellWorker 与真实 SSH 接入

- 新增内部 AMD64 ELF `ShellWorker.gapp`，每个工作进程拥有独立地址空间、Shell::Session、当前工作目录及 slave 端点。前端通过专属 master 端点使用版本化有界命令、输出和完成状态协议。
- syscall 64 ShellWorkerOpen 仅接受经授权的本地管理前端或运行中的可信 SSH 服务进程请求，启动参数固定，不允许指定任意 ELF 或继承管理权限。工作进程在内核主上下文创建，全局最多四个活动工作进程，每个前端最多一个活动工作进程。
- ShellWorker ELF 使用构建期 SHA-256 与文件大小验证，不能仅凭文件名启动。普通 ISO、Hybrid ISO、私有 SSH 部署及专项镜像清单已增加第七个内部应用。
- SSH PTY 交互命令及 exec 已使用独立工作进程，保留现有认证、Host Key 校验、加密、终端编辑、远端窗口流控及退出状态。非 PTY 的传统交互 shell 路径暂时保持原实现。
- Pacific Terminal 普通命令已接入工作进程，本地管理命令仍由原可信前端执行，不改变 GUI 布局和编辑器。当前该接入仅完成编译验证，尚待真实 GUI 验收。
- AMD64 内核与七个应用构建通过（9.7 秒）。真实 OpenSSH BIOS Desktop/Headless 2/2 通过（45.3 秒），UEFI x64 Desktop/Headless 2/2 通过（130.7 秒）。四个场景均通过授权命令、拒绝错误密钥和用户、远程管理权限拒绝、交互 PTY 及后续会话恢复。
- SSH 输出中的 ps 已实际观察到独立工作进程与阻塞等待的 SSH 前端。尚需专项资源稳定性、GUI 工作进程回收、协议边界和同名 ELF 篡改拒绝验收，不能仅凭当前 SSH 功能通过宣称整阶段完成。

#### Phase 4.10.3c：Pacific Terminal 实际应用验收

- UEFI x64 + APIC + Desktop 真实 GUI 与 OpenSSH 联合验收通过，耗时 112.4 秒。
- 通过 QMP 注入真实键盘事件执行 version、pwd、cd /Documents、pwd、ls，观察到独立 PTY 工作进程命令完成标记及额外的独立 PID。
- Terminal 退出后，前端物理页回收及进程回收标记通过；随后 SSH 查询确认前端和对应工作进程 PID 均已消失。
- 本地可信 Terminal 的服务管理参数校验、服务枚举、检查、停止、重启、原 SSH 进程替换与主机身份保持均通过。远程服务管理权限继续被拒绝。
- 修正 QMP 测试辅助函数的 slash、dot 和大写字符输入映射。进程清单验收只排除正在执行 ps 的瞬时查询工作进程，保留其他持久进程 PID 的精确比较。
- 当前 GUI 验收已验证实际命令传输与进程生命周期；尚未逐字符核对图形输出，也未完成真实硬件验收。

#### Phase 4.10.3d：SSH 会话资源稳定性

- BIOS Desktop 与 Headless 分别完成 120 秒连续 SSH 会话稳定性测试，总耗时 302.4 秒，每种模式均完成 7 次周期采样及最终基线比较。
- Desktop 内存统计保持 Total 524160 KiB、Free 495096 KiB、Allocated 17776 KiB、Reserved 11288 KiB。
- Headless 内存统计保持 Total 524160 KiB、Free 503196 KiB、Allocated 9676 KiB、Reserved 11288 KiB。
- 两种模式的持久进程 PID 集合均保持不变，仅排除当前执行 ps 的瞬时查询工作进程。重复创建和关闭真实 SSH ShellWorker 未观察到物理内存增长或残留进程。
- 此结果属于有限时间 QEMU 稳定性验收，不代表全天候运行或真实硬件功耗已经验证。

#### Phase 4.10.3e：ShellWorker 协议边界验收

- `shell_worker_protocol_test.cpp` 严格 C++17 编译通过，穷举全部 16777216 种消息类型与 16 位长度组合，其中 386 种合法、16776830 种拒绝，全部符合预期。
- 全部 256 种协议版本、超过 16 位范围的长度参数及 32 位小端完成状态编码测试通过。
- SSH TerminalOutput 宿主回归通过，覆盖零信用、部分信用、窗口恢复、FIFO 顺序、最大包限制、CRLF 转换和传输失败时数据保留。
- 协议编码穷举不等于完整流式协议模糊测试，仍需独立 ELF 身份拒绝及最终镜像兼容性验收。

#### Phase 4.10.3f：ShellWorker 身份校验与运行时回归

- 实际启动路径统一使用 ShellWorker::verify_image 校验构建期 SHA-256 和完整文件大小。
- 内核自检验证原始 ELF、同尺寸副本、保留字节修改后的合法 ELF、空指针和错误长度；修改副本被身份校验拒绝，恢复原字节后重新通过，临时物理页全部回收。
- 默认 AMD64 内核及七个应用构建通过（8.7 秒），混合验收镜像构建通过（92.9 秒）。
- 最新 BIOS 4/4（39.1 秒）、UEFI x64 4/4（51.2 秒）全部通过，包含 ShellWorker 身份自检、TTY 阻塞等待、Ring3 ABI、生命周期及既有运行时验收条件。
- 当前结果证明身份校验函数在实际内核中有效；下一项为独立篡改启动模块的真实启动授权拒绝测试。

### Phase 4.10.3f：ShellWorker 可信身份与实际启动拒绝验收（2026-12-25）

- 内核在创建 ShellWorker ELF 进程及分配 TTY 端点之前，校验启动模块的完整长度及构建时固化的 SHA-256 摘要，不再仅依赖文件名识别可信内部应用。
- 正向身份探针覆盖原始镜像、空指针、截断镜像、ELF 保留字节修改及恢复，并检查物理页分配与回收的一致性。
- 负向专项构建通过修改 ELF identification 第 9 字节生成同名、同长度但摘要不同的 ShellWorker.gapp；使用正式内核构建独立 Headless ISO，构建脚本确认原始应用及内核内容未被负向镜像打包过程修改。
- 专项镜像路径：build/runtime-acceptance/shell-worker-negative/headless.iso，仅用于验收，禁止部署或发布。
- 测试脚本：tests/x86_64/test_shell_worker_identity_qemu.py。UEFI 使用只读 pflash 固件及独立可写变量存储副本，避免直接使用 -bios 加载 EDK2 固件导致的宿主启动失败。
- 实际验收：QEMU TCG、512 MiB、单 vCPU，BIOS/UEFI 2/2 通过，退出码 0，耗时 8.1 秒。确认不可信 ShellWorker 实际启动被拒绝，进程、TTY 会话及端点、物理内存资源无泄漏，Ring3 TTY ABI、阻塞等待及超时、用户 ELF 执行、服务注册表和 Headless 运行时正常。
- 本专项通过不代表整个 Phase 4 已完成验收。仍需完成正常可信镜像、正式镜像兼容性及 Desktop/Headless、SSH、PTY 综合回归。当前身份机制属于构建时固定摘要校验，不等价于通用代码签名、Secure Boot 或运行时完整性度量体系。

### Phase 4.10.4：可信 ShellWorker 与通用终端综合回归（2026-12-25）

基于当前源码重新构建包含全部 7 个应用的 Desktop/Headless 混合启动验收镜像，构建及镜像内容校验通过，耗时 142.6 秒。

| 验收项目 | 实际结果 | 耗时 |
|---|---|---:|
| QEMU BIOS Runtime：Desktop/Headless，网络开启与关闭 | 4/4 PASS | 39.1s |
| QEMU UEFI x64 Runtime：Desktop/Headless，网络开启与关闭 | 4/4 PASS | 50.4s |
| QEMU BIOS SSH：Desktop/Headless | 2/2 PASS | 51.7s |
| QEMU UEFI x64 SSH：Desktop/Headless | 2/2 PASS | 177.4s |
| VirtualBox BIOS/UEFI：Desktop/Headless | 4/4 PASS | 137.5s |

以上五组测试全部返回退出码 0，合计 16/16 场景通过。正常运行时回归包含可信 ShellWorker 身份校验、Ring3 TTY ABI、阻塞等待及超时、用户态内存复制安全、跨进程端点访问拒绝、正常退出及异常退出资源回收。SSH 回归确认严格主机身份验证、公钥认证、非法密钥及用户拒绝、远程服务管理权限隔离、交互式 PTY、共享 ShellSession 和会话恢复。netstat、ps、free、ls 命令正常返回。VirtualBox Desktop 在 BIOS 和 UEFI 下均通过 Terminal 启动、渲染、键盘输入、退出及资源回收测试。

与此前 ShellWorker 篡改镜像 2/2 专项合计，本轮已通过 18 个运行场景。私有 SSH 测试镜像使用临时身份，不得发布或提交。上述结论限定于虚拟机验收环境，不代表真实硬件、通用 POSIX PTY、完整 Job Control 或生产级可写文件系统已经通过验收。

#### Phase 4.10.5：正式构建与跨固件补充验收（2026-12-25）

- build.bat 正式构建产物检查新增 Terminal.gapp、SSHService.gapp、ShellWorker.gapp 非空验证，覆盖全部七个应用。
- build.bat grubiso 正式混合 ISO 构建成功，退出码 0，耗时 96.0 秒，镜像大小 59435008 字节，路径 build/x86_64/yuanxiangos-hybrid.iso。ELF64、Multiboot2、混合引导结构和 SHA-256 验证通过。
- 正式 ISO 的 SHA-256 文件独立复核通过，/boot/apps 包含全部七个应用，/boot 目录未发现 private 子目录。实际提取 GRUB 配置并通过专项参数及私有模块隔离检查。
- QEMU UEFI IA32 固件下 AMD64 运行时回归 4/4 通过，耗时 49.3 秒，覆盖 Desktop/Headless 及有网/无网组合。与前述 BIOS、UEFI x64、SSH、VirtualBox 及身份拒绝专项合计，本轮 22/22 虚拟机运行场景通过。
- 宿主 partition-table-test、vfs-test、block-write-policy-test、fat32-test、persistent-store-test、capability-tests 六个 Make 目标全部通过，耗时 8.2 秒。其中持久事务 20 个写入/Flush 边界及三类故障模型合计 60/60，512 个单字节损坏场景及可信应用 128 个单字节修改测试通过。
- IA32 固件测试是在 QEMU 中运行 AMD64 内核，不代表 LattePanda 真机验收，也不代表旧版 i386 内核已经获得 Phase 4 全部功能。

### Phase 4 基础实施阶段验收结论（2026-12-25）

状态：限定范围阶段验收通过，进入 Phase 5。

已交付 MBR/GPT 分区解析、块设备读写基础、VFS、进程文件描述符、FAT32 只读后端、Storage Manager、介质代际隔离、双槽持久事务、有界持久文件层、配置及日志持久化适配、只读页缓存、每进程文件视图、通用 TTY/PTY 对象及独立 ShellWorker 双向 IPC。Pacific Terminal 和 SSH 已完成真实应用接入及资源生命周期验收。

最终回归：22/22 虚拟机运行场景通过，六个宿主 Make 测试目标通过，正式 AMD64 混合 ISO 构建及 SHA-256 校验通过。实际 ISO 内 GRUB 配置已验证全部七个应用加载、Desktop/Headless 启动入口及专项参数隔离。默认保持 PIC/PIT 和既有网络策略，正式运行环境不授权生产磁盘写入。

保留限制：通用可写磁盘文件系统、生产介质授权、真实硬件断电恢复、独立挂载 namespace、完整 POSIX termios/作业控制、通用 IPC 对象体系及并发多客户端 SSH 尚未完成。现有有界持久文件层和进程文件视图不能等同于完整生产文件系统及容器隔离。后续通用事件等待及 IPC 扩展与 Phase 5 衔接。容器专用资源隔离暂缓，不作为当前阶段验收条件。

### Phase 5 实施路线

1. Phase 5.1：每 CPU 状态与描述符基础。建立有界 CPU 运行状态表、逻辑 CPU 编号与 APIC ID 映射、BSP 注册、独立 GDT/TSS/IST 和内核栈所有权。先保持单核执行与已有公开 ABI 不变。
2. Phase 5.2：独立 AP 启动路径。验证低地址 trampoline 内存所有权、INIT/SIPI、有界启动超时、AP Long Mode、独立描述符和安全停驻。先在独立专项配置中启动 AP，禁止其进入未同步的进程、内存、设备和服务代码。
3. Phase 5.3：SMP 并发基础。明确原子操作、锁顺序、中断保存、每 CPU 当前上下文、地址空间活动 CPU 集合、IPI 与 TLB shootdown，并通过真实并发专项验收。
4. Phase 5.4：多核调度及 FPU/SIMD 上下文。建立每 CPU 调度队列、进程迁移、跨核唤醒及共享资源同步；在完整上下文保存恢复验证前保持用户态 FPU/SIMD 限制。
5. Phase 5.5：通用等待队列及事件通知。迁移现有 TTY 等待机制，逐步统一 Socket、存储、定时器及 IPC 等待，避免丢失唤醒、过期事件和退出后的悬挂引用。
6. Phase 5.6：按需时钟、设备中断与低功耗。建立可测量的空闲时间统计、按需唤醒、IRQ 亲和性及安全回退，根据真实平台能力再引入电源状态控制。

Phase 5.1 当前状态：in_progress。已有 CPU 拓扑发现支持最多 256 个 MADT Local Controller，但 running_cpu_count() 固定返回 1；GDT64 当前使用全局单份 GDT、TSS 和 16KiB Double Fault IST 栈。现有 Multiboot2 bootstrap 仅适用于 BSP，不能直接作为 AP 启动入口。第一步只建立每 CPU 基础设施，不提前启用多核调度。

#### Phase 5.1.1：有界 CPU 运行状态表（2026-12-25）

- 新增 kernel/platform/cpu_runtime_table.h，固件拓扑发现容量仍为 256，第一版运行状态表独立限制为 8 个逻辑 CPU。
- BSP 固定为逻辑 CPU 0，支持稀疏及完整 32 位 APIC ID 映射。禁用 CPU 不进入运行表，超出容量的 CPU 单独计数，重复 APIC ID、缺失 BSP 和错误计数均被拒绝。
- ACPI 不可用或拓扑校验失败时保留 BSP-only 安全回退。其他 CPU 当前仅处于 Discovered 状态，不视为在线 CPU。
- 宿主 cpu-runtime-table-test 四组测试全部通过，耗时 3.0 秒。生产 AMD64 内核接入运行状态表后编译、链接及 Multiboot2 检查通过，耗时 9.9 秒。
- 当前仍为 BSP 独占运行模型，尚未启动 AP，未改变进程调度、中断路由及用户态 ABI。下一步验证独立 CPU 描述符和运行状态表的真实固件拓扑集成。

#### Phase 5.1.1：CPU 运行状态表实际拓扑验收完成

- 最新 Desktop/Headless 混合验收镜像构建成功，耗时 125.6 秒。
- QEMU UEFI x64 的 1/2/4/8 vCPU 与 Desktop/Headless 组合共 8/8 通过，耗时 36.5 秒。验证逻辑编号连续、APIC ID 唯一、BSP 与 CPUID 身份一致、其他处理器仅为 Discovered 状态。
- QEMU BIOS 的 1/4 vCPU 与 Desktop/Headless 组合共 4/4 通过，耗时 6.8 秒。严格 ACPI 不可用回退保持 BSP-only。
- 全部 12 个场景继续保持 PIC/PIT、单核抢占调度及后台进程执行回收能力。未启动任何 AP。
- Phase 5.1.1 验收完成，进入 Phase 5.1.2 独立 GDT/TSS/IST 基础设施实现。

#### Phase 5.1.2：独立 CPU 描述符与 BSP 硬件激活验收

- 新增 kernel/arch/x86/cpu_descriptors64.h，封装独立 GDT、104 字节 TSS、10 字节 GDTR 及 RSP0/IST 配置。描述符对象禁止复制和移动，避免内部地址失效。
- 宿主 cpu-descriptors64-test 三组测试全部通过，耗时 2.8 秒。验证八组独立描述符、独立栈地址、TSS 编码、RSP0 更新隔离、非法地址拒绝及事务式初始化。
- 重构 AMD64 GDT 实现，保持原有内核和用户态段选择子不变。实际 BSP 初始化通过 LGDT/LTR、SGDT/STR、TSS busy 状态、描述符基址、IST 地址及 RSP0 更新恢复自检。
- 生产 AMD64 内核编译、链接及 Multiboot2 检查通过，耗时 11.4 秒。
- 修复独立 AMD64 探针缺少 Phase 4 TTY 实现链接依赖的问题，直接链接生产 tty.cpp，不使用桩函数。探针重新编译通过（9.2 秒），独立 ISO 构建通过（3.1 秒）。
- 最新混合验收镜像构建通过（140.3 秒）。UEFI x64 1/2/4/8 vCPU 与 Desktop/Headless 组合 8/8 通过（35.0 秒）；BIOS 严格 ACPI 回退组合 4/4 通过（6.3 秒）。全部场景强制验证 BSP GDT/TSS/IST 激活、自检、单核抢占及后台进程执行回收。
- 八组独立描述符目前仅完成宿主数据结构验证，实际硬件激活仅发生在 BSP。尚未为 AP 分配实际运行栈、加载 AP 独立 TSS 或启动 AP，不得将本次结果描述为 SMP 调度完成。

- 独立 AMD64 内核探针实际 QEMU 启动验收通过，耗时 1.3 秒。GDT/TSS/RSP0/IST、PMM、Heap、VMM、Ring3、ELF64、用户内存、GUI IPC、重定位、模块加载及资源回收均通过。

#### Phase 5.1.3：AP 私有运行资源准备（实施中）

现有 PMM 将低于 1MiB 的全部物理页保留，普通分配器仅从 1MiB 以上分配 RAM，仍限定 BSP 主上下文使用。reserved_range() 只能证明指定范围不参与普通 RAM 分配，不能证明该区域可安全用于 AP trampoline。因此本步骤不修改低地址内存保留策略，也不写入任意低地址物理页。

先为每个候选 AP 建立独立资源对象，包含 32KiB 内核栈、16KiB Double Fault IST 栈及独立 GDT/TSS。最多七个 AP，栈资源预算上限 336KiB（84 个物理页），描述符及管理元数据另计。所有分配、初始化、验证和未启动资源回收由 BSP 完成。资源准备失败必须安全回退，不发布部分初始化的可启动 CPU。正式启动 AP 前还需独立验证 trampoline 所有权、页表、启动参数发布及不可安全回收的超时状态。

#### Phase 5.1.3：AP 私有运行资源验收完成

- 新增 cpu_private_resources.h，实现独立栈资源及描述符所有权管理，区分 Empty、Prepared、Published、Quarantined 状态。已经发布的启动资源不得因超时而直接回收。
- 宿主 cpu-private-resources-test 五组测试全部通过，耗时 6.0 秒，覆盖分配失败、映射失败、初始化失败、非法物理地址、未发布资源回收及失败隔离。
- 新增 cpu_private_resources_probe.h，使用真实 PMM 和 VMM 验证候选 AP 的私有栈分配、Supervisor 映射、清零、数据隔离、独立 GDT/TSS 及物理页精确回收。
- AMD64 内核构建通过（11.3 秒），混合验收镜像构建通过（236.9 秒）。UEFI x64 1/2/4/8 vCPU 与 Desktop/Headless 组合 8/8 通过（33.9 秒），BIOS 严格 ACPI 回退组合 4/4 通过（6.4 秒）。
- 最大候选 AP 数量为七个，专项同时分配最多 84 页、336KiB 私有栈资源，并在自检结束后全部回收。当前不为未启动的 AP 永久占用这些栈资源。
- Phase 5.1 基础验收完成。全部运行场景仍仅有 BSP 执行，未发送 INIT/SIPI，未修改低地址内存，未启用多核调度。

### Phase 5.2：AP 启动与安全停驻（限定范围验收完成）

第一步建立低地址 trampoline 的专属物理内存所有权。现有 Multiboot2 规范化内存图保留原始 boot info，并记录模块和 framebuffer；PMM 默认保留整个低于 1MiB 的区域。因此不能将 Reserved 状态直接解释为可写 RAM。必须单独验证固件可用内存范围、保留区域重叠、启动模块、原始 boot info、EBDA 等边界，之后才能在独立验收配置下写入 trampoline。

启动实现仅针对已验证的 xAPIC 物理目标 ID，不使用广播 INIT/SIPI。AP 必须拥有独立 GDT/TSS/IST、私有内核栈和安全异常入口。初次 AP 启动仅执行身份确认、Long Mode 及描述符检查，发布确认后进入停驻，不调用现有单核进程调度器、PMM、Heap、设备驱动或系统服务。

#### Phase 5.2.1：AP trampoline 低地址内存选择策略

- 新增 kernel/platform/ap_trampoline_memory.h，候选页限制在 0x10000 至 0xA0000（不含）之间，要求 4096 字节对齐、完整可用 RAM 覆盖，以及经过验证的 conventional memory 和 EBDA 边界。
- 拒绝任何非可用内存类型重叠、显式保留区域重叠、无效内存图、范围溢出及未知平台边界。
- SIPI 向量按物理页地址右移 12 位编码，不接受不对齐或超出候选范围的地址。
- 宿主 ap-trampoline-memory-test 四组测试全部通过，耗时 4.4 秒。
- 当前仅完成纯策略层验收，候选地址不是写入授权。尚未建立真实低地址内存声明、排他所有权、trampoline 写入及 AP 启动路径。

#### Phase 5.2.2：Trampoline 生命周期与所有权状态机

- 新增 ap_trampoline_claim.h，区分 Empty、Claimed、Published、Quarantined 四种状态，禁止复制及移动。
- 未发布资源允许撤销声明，已发布资源禁止因启动超时而回收，隔离状态在当前启动周期内不可逆。
- 宿主 ap-trampoline-claim-test 三组测试全部通过，耗时 2.5 秒。
- 当前状态机不提供真实物理内存所有权证明，调用者仍须建立独立、可验证的低地址 RAM 授权机制。尚未执行 trampoline 写入或 INIT/SIPI。

#### Phase 5.2.3：启动内存边界与排除列表

- 新增 ap_boot_memory_view.h，保守解码传统 BDA conventional memory 与 EBDA 边界，拒绝未知或不一致的边界。
- 固定 64 项启动资源排除列表，支持跨页重叠排除；容量耗尽或整数溢出使整个视图失效，不允许使用部分有效的排除信息。
- 宿主 ap-boot-memory-view-test 三组测试全部通过，耗时 2.3 秒。Phase 5.2 目前累计十组纯策略及生命周期状态机测试通过。
- 下一步接入真实 Multiboot2 启动信息及平台内存边界，只读检查候选页。候选页检查通过仍不等于取得排他物理内存所有权。

#### Phase 5.2.4：真实启动内存候选页只读验收

- BIOS 路径在 bootstrap 页表仍然映射低地址时读取 BDA 的 EBDA segment 和 conventional memory 字段，并保存到内核静态存储。永久 VMM 不重新映射零地址页。
- UEFI 路径不采用未经保证的传统 BDA 数据，缺少可信边界时拒绝选择 trampoline 页面。
- 候选页检查结合实际 Multiboot2 内存图、原始 boot info、内核、启动模块、framebuffer 排除范围及 Supervisor identity mapping。
- AMD64 内核构建通过（11.2 秒），混合验收镜像构建通过（144.4 秒）。本轮 BIOS 1/4 vCPU 的 Desktop/Headless 组合 4/4 发现候选页（6.2 秒）；UEFI x64 1/2/4/8 vCPU 的 Desktop/Headless 组合 8/8 安全拒绝（33.2 秒）。所有运行场景通过，实际运行 CPU 数量仍为 1。
- BIOS 当前能够发现低地址候选页，但严格 ACPI 策略无法取得可信 MADT；UEFI 能取得可信 MADT，但缺少低地址内存授权。下一项将使用独立 BIOS QEMU 专项构建，复用已有受限 ACPI 兼容策略。不得放宽正式内核的 ACPI 规则，不得将 UEFI 的候选页猜测作为写入授权。

#### Phase 5.2.5：独立 BIOS AP 启动前置条件验收（PASS）

- 新增 AP_STARTUP_FIXTURE 专项构建及独立 ISO 打包授权机制，正式构建默认不包含专项启动代码。
- 专项镜像构建耗时 30.1 秒，Desktop/Headless 镜像均完成打包校验，正式内核及正式 ISO 的 SHA256 保持不变。
- 新增 tests/x86_64/test_ap_startup_qemu.py，使用 QEMU TCG、512 MiB 内存、SeaBIOS，覆盖 Desktop/Headless 与 1/2/4/8 vCPU 的全部八种组合。
- 实际 QEMU 验收 8/8 PASS，耗时 21.2 秒。可信 MADT 拓扑、低地址候选页发现、CPU 私有资源自检、BSP 独占执行及 APIC 中断运行条件均通过。
- 当前所有场景仍然只运行 BSP。尚未取得 trampoline 页排他所有权，未写入 trampoline，未发送 INIT/SIPI，不代表 SMP 已经实现。
- 下一步建立低地址启动页的明确所有权、运行时授权和生命周期管理，验证写入、恢复及失败隔离后，再接入 AP trampoline 汇编代码。

#### Phase 5.2.6：专用低地址 ELF 启动页交付验收（PASS）

- 新增运行时专项授权解析器，必须存在唯一且完整的 yuanxiangos.ap_startup=fixture 参数，缺失、重复及畸形参数均拒绝。宿主机测试 14/14 PASS。
- 新增独立 linker64_ap_fixture.ld，仅专项构建使用。GRUB 通过独立 PT_LOAD 加载物理地址 0x70000 至 0x70fff 的完整 4096 字节初始化页面，ELF 段权限为 RW，不包含执行权限。
- 自动检查 ELF64 程序头、低地址加载段唯一性、页面地址、大小、对齐及完整初始化内容。Multiboot2 头验证通过。
- 专项镜像构建 16.4 秒，正式构建产物在专项打包期间保持不变。QEMU 实际运行 8/8 PASS，耗时 20.7 秒，其中六个多核场景完整验证 GRUB 交付的 4096 字节内容，两个单核场景拒绝进入启动页操作。
- 默认正式内核重新构建通过（14.5 秒），仍使用原始链接布局，不存在低地址专项 PT_LOAD，也不包含 AP 专项日志标记。
- 当前证据仅适用于受控 BIOS QEMU 专项环境。尚未执行内核启动页写入、发布或 INIT/SIPI。ELF 段权限不等同于实际页表 NX 权限，后续执行 trampoline 前必须另外验证页表和 CPU 执行权限。

#### Phase 5.2.7：专用启动页所有权与写入恢复验收（PASS）

- 专项运行环境结合独立 ELF 加载段、GRUB 完整页面交付、可信 BIOS 内存边界、启动资源排除及 Supervisor 可写 identity mapping，建立 BSP 独占的启动页面 claim。
- 专用物理页面为 0x70000，大小 4096 字节，对应 SIPI vector 0x70。普通 PMM 仍然保留整个首个 1 MiB，不允许通过通用 release 接口释放该专用页面。
- 完成两组互补模式的全页写入、读回及原始加载内容恢复，检查 PMM 统计一致性和永久页表零地址保护。成功后释放未发布的逻辑 claim，但物理页面仍归专项内核独占。
- 专项镜像构建通过（16.8 秒），正式构建产物保持不变。QEMU Desktop/Headless 1/2/4/8 vCPU 场景 8/8 PASS（20.7 秒），六个多核场景写入恢复成功，两个单核场景拒绝写入。
- 当前没有发布 trampoline、发送 INIT/SIPI 或启动任何 AP。下一步实现受限 AP trampoline 指令与启动上下文，验证真实模式至长模式的转换，以及独立 AP 栈和异常处理资源。

#### Phase 5.2.8：AP trampoline 与启动上下文（实施中）

- 新增 64 字节、16 字节对齐的 StartupContext，固定页面内偏移 0xE00，包含 CR3、逻辑 CPU ID、APIC ID、NX 状态、私有栈、入口地址、资源地址及原子握手字段。
- 宿主机启动上下文测试通过：18 项参数验证及 5 项握手检查。
- 新增 16/32/64 位 AP trampoline 汇编原型。修复四处 NASM 绝对重定位错误，保持 -Wall -Werror，生成 3584 字节独立二进制。
- 汇编清单确认实模式段内 LGDT 偏移、保护模式与长模式远跳转地址、GDTR 物理基址编码符合固定 0x70000 页面布局。
- 当前仅完成静态汇编与 ABI 验证，尚未执行 trampoline。继续实现独立异常 IDT、AP 私有 GDT/TSS 激活、有效执行权限检查及有界 IPI 控制。

#### Phase 5.2.8：未武装 trampoline 与私有启动资源准备验收（PASS）

- 新增有效页表执行权限查询，检查四级页表的 Present、Supervisor 和 NX 条件，不修改现有映射。
- 新增独立 AP 异常 IDT，全部 256 个门使用私有 IST1 与终止处理入口，不进入 BSP 的异常处理、设备 IRQ 或调度器。宿主机测试及私有描述符激活汇编检查通过。
- 专项内核嵌入实际 3584 字节 trampoline，建立真实 CR3、目标 APIC ID、私有栈、GDT/TSS、IDT 和入口地址上下文。运行时复制并读回验证后恢复启动页，回收未发布的私有栈。
- 专项镜像构建通过（19.3 秒），正式构建产物保持不变。QEMU Desktop/Headless 1/2/4/8 vCPU 场景 8/8 PASS（21.1 秒），六个多核场景通过准备测试，两个单核场景安全拒绝。
- 默认正式内核重新构建通过（16.9 秒），未发现 AP 专项入口符号或日志标记。
- 当前仍未发送 INIT/SIPI，实际运行 trampoline 与私有描述符激活尚未验证。进入 Phase 5.2.9，实施启动期间临时异常保护、定向 IPI 编码、有界等待及单 AP 停驻验收。

#### Phase 5.2.9：定向 AP 启动控制（实施中）

- 新增 xAPIC INIT/SIPI 编码策略，仅允许指定的非 BSP 物理目标及 vector 0x70，禁止广播和任意 IPI。
- 新增单次启动顺序状态机，采用 PIT tick 延迟、有界握手等待及失败即终止策略，不重复启动可能已经执行的 AP。
- 宿主机 IPI 编码测试和启动顺序测试均通过，覆盖五个操作失败边界、未发布资源拒绝、目标和向量验证以及最终 Parked 握手。
- 当前测试仅使用模拟回调，尚未进行实际 ICR 寄存器写入。

#### Phase 5.2.9：首次真实单 AP 启动验收

- 实现专项 xAPIC ICR 定向 INIT/SIPI 发送接口、单次启动执行器、持久启动资源发布及有界 PIT 等待。准备资源和实际启动资源使用独立对象。
- yuanxiangos.ap_startup=fixture 仅授权准备测试；yuanxiangos.ap_startup=execute 才授权实际启动。execute 镜像必须同时取得独立打包授权，并输出至专用目录。
- 默认准备专项重新构建通过（22.6 秒），QEMU 8/8 PASS（21.0 秒），所有场景均拒绝实际启动 AP。
- execute 专项镜像构建通过（23.4 秒），正式构建产物保持不变。
- 首次真实启动验收 Headless 1/2 vCPU 场景 2/2 PASS（5.2 秒）。1 vCPU 安全拒绝；2 vCPU 成功发送定向 INIT/SIPI，目标 AP 进入长模式并完成私有 GDT/TSS/IDT 激活验证，随后进入 Parked 状态。
- 这是 YuanxiangOS 首次通过 QEMU 实际 AP 启动验收。AP 尚未参与调度、设备中断或共享服务，BSP 仍是唯一可调度 CPU。启动页及已发布私有资源必须保留至本次启动结束。
- 当前结果仅覆盖受控 SeaBIOS QEMU TCG 环境，不代表生产 SMP、UEFI AP 启动或真实硬件验收完成。继续扩展 Desktop/Headless 测试矩阵并验证超时隔离及资源保留。

#### Phase 5.2.9：真实单 AP 停驻完整矩阵验收（PASS）

- QEMU BIOS Desktop/Headless 1/2/4/8 vCPU 全部八种组合通过（21.5 秒）。六个多核场景分别完成一个目标 AP 的真实启动与停驻，两个单核场景拒绝启动。
- 实际串口证据确认顺序：APIC PIT DELIVERY PASS → STARTUP RESOURCES PUBLISHED → INIT SENT → SIPI SENT → PRIVATE DESCRIPTORS VERIFIED; AP PARKED → ONE AP PARKED; BSP SCHEDULER RETAINED → RUNTIME READY。
- 默认正式内核重新构建通过（11.1 秒），未发现 AP 执行专项符号与日志标记。
- 下一步明确已发现、已启动停驻、启动结果不确定以及可调度 CPU 的状态区别，并验证打包授权拒绝与已发布资源保留机制。当前仍禁止 AP 参与调度。

#### Phase 5.2.10：CPU 启动状态与可调度状态分离（PASS）

- 新增 Discovered、StartupPending、Parked、StartupUncertain 状态转换，由 BSP 独占更新。AP 不直接访问 CPU runtime table。
- CPU 启动状态宿主机测试通过，不允许重复启动已停驻或启动结果不确定的 CPU。
- AP 专项打包隔离测试 27/27 PASS（3.2 秒），覆盖普通内核拒绝、授权冲突、输出路径隔离及有效产物 SHA256 保持不变。
- execute 专项构建通过（22.5 秒），真实启动 QEMU 矩阵 8/8 PASS（21.4 秒）。六个多核场景 STARTED=2、PARKED=1、UNCERTAIN=0、SCHEDULABLE=1，其余 AP 保持 Discovered。
- preparation 专项构建通过（18.3 秒），QEMU 矩阵 8/8 PASS（21.2 秒）。所有场景 STARTED=1、PARKED=0、UNCERTAIN=0、SCHEDULABLE=1，不发送 INIT/SIPI。
- 下一步实施实际启动握手超时故障注入，验证已发布资源不回收、不重试、不误判为可调度 CPU，以及 BSP 后台服务继续运行。

#### Phase 5.2.11：真实 PIT 握手超时及启动资源保留（PASS）

- 新增独立 yuanxiangos.ap_startup=timeout 启动授权，必须同时获得 startup、execute、timeout 三项打包授权，输出限定于专用 timeout 目录。
- 授权解析宿主机测试 25/25 PASS。超时专项镜像构建通过（18.1 秒）。
- QEMU BIOS Desktop/Headless 1/2/4/8 vCPU 完整矩阵 8/8 PASS（35.2 秒）。六个多核场景真实发送 INIT、故意不发送 SIPI，通过实际 PIT 100 ticks 握手等待触发超时；两个单核场景安全拒绝。
- 超时场景记录 FAILURE RESULT=5、STAGE=00000001，启动页及12页私有栈保持 Published，拒绝释放，PMM统计符合预期。目标 AP 记录为 StartupUncertain，其余 AP 保持 Discovered，STARTED=1、PARKED=0、UNCERTAIN=1、SCHEDULABLE=1。
- 打包授权负向测试扩展至43项，43/43 PASS（5.5 秒）。已有正式内核、专项内核及三种有效专项镜像的SHA256保持不变。
- 最新代码正常 execute 镜像构建通过（23.5 秒），QEMU 8/8 PASS（21.7 秒）；preparation 镜像构建通过（22.2 秒），QEMU 8/8 PASS（21.8 秒）。本轮三个专项矩阵合计24/24 PASS。
- 默认正式内核构建通过（10.7 秒），不存在AP启动执行、超时及专项CPU状态报告标记。
- 本次超时测试覆盖真实INIT之后未发送SIPI的情况，尚未覆盖已发送SIPI后AP迟到的情况。后续必须保持已经发布的资源与上下文不可被其他AP覆盖，不得根据超时结果推断目标处理器不会继续执行。

#### Phase 5.2.12：多 AP 独立启动资源与逐核启动（实施中）

- 下一阶段采用每个AP独立的低地址启动页面、上下文、GDT/TSS、异常IDT及私有栈，禁止覆盖可能被迟到AP访问的启动上下文。
- 最大运行时CPU数量仍为8。先实现最多7个AP的独立资源规划及宿主机验收，再接入逐核启动；所有AP仍仅允许停驻，不参与共享调度和服务。

##### Phase 5.2.12：独立启动槽位静态验证（PASS）

- 启动槽位规划宿主机测试通过，支持1至8个运行时CPU，最多7个AP独占启动页面，已发布、停驻及启动结果不确定的槽位不可重新分配。
- trampoline支持编译期指定BASE，七个版本的物理地址为0x70000至0x76000，SIPI向量为0x70至0x76，每个版本3584字节，合计25088字节。
- NASM专项验证通过（2.9秒），七个版本内容互不相同，五种非法地址均拒绝，默认版本与之前已通过真实单AP验收的二进制逐字节一致。
- 七页独立初始化内容测试通过（1.4秒），共28672字节，覆盖42种跨页错误匹配及首尾字节损坏检测。
- 下一步使用独立多AP专项内核验证GRUB实际交付完整七页启动区域，不改变已有单AP专项链接布局，不发送IPI。

#### Phase 5.2.10：CPU 启动状态与可调度状态分离（PASS）

- 新增 Discovered、StartupPending、Parked、StartupUncertain 状态转换，由 BSP 独占更新。AP 不直接访问 CPU runtime table。
- CPU 启动状态宿主机测试通过，不允许重复启动已停驻或启动结果不确定的 CPU。
- AP 专项打包隔离测试 27/27 PASS（3.2 秒），覆盖普通内核拒绝、授权冲突、输出路径隔离及有效产物 SHA256 保持不变。
- execute 专项构建通过（22.5 秒），真实启动 QEMU 矩阵 8/8 PASS（21.4 秒）。六个多核场景 STARTED=2、PARKED=1、UNCERTAIN=0、SCHEDULABLE=1，其余 AP 保持 Discovered。
- preparation 专项构建通过（18.3 秒），QEMU 矩阵 8/8 PASS（21.2 秒）。所有场景 STARTED=1、PARKED=0、UNCERTAIN=0、SCHEDULABLE=1，不发送 INIT/SIPI。
- 下一步实施实际启动握手超时故障注入，验证已发布资源不回收、不重试、不误判为可调度 CPU，以及 BSP 后台服务继续运行。

##### Phase 5.2.12：七页 GRUB 实际交付与只读验证（PASS）

- 独立多AP ELF布局修复通过，Multiboot2头位于文件偏移0x1000，低地址PT_LOAD完整保留0x70000至0x76fff共28672字节，内核入口保持0x101000。
- 新增--multi-prepare构建模式及--allow-ap-multi-prepare打包授权，禁止与execute、timeout授权混用，镜像限定于独立multi-prepare验收目录。
- Desktop/Headless专项镜像构建通过（17.0秒），正式内核、正式ISO及单AP专项内核SHA256保持不变。
- QEMU BIOS Desktop/Headless 1/2/4/8 vCPU矩阵8/8 PASS（21.1秒），每个场景均验证完整七页独立初始化载荷，总计56次页面验证通过。
- 七页均通过低地址内存资格、映射及载荷内容检查，PMM统计保持不变，零地址仍未映射；未进行启动页写入、资源发布或INIT/SIPI发送。
- 所有场景STARTED=1、PARKED=0、UNCERTAIN=0、SCHEDULABLE=1，BSP后台任务执行与回收正常。
- 本阶段仅证明受控BIOS QEMU环境下七页实际交付及只读检查成立，不代表多AP实际启动、真实硬件兼容性或SMP调度已经完成。
- 下一步补齐multi-prepare打包隔离负向测试，再实现每个AP独立启动页的所有权确认、写入恢复、私有上下文准备及生命周期管理。

- AP启动专项打包隔离测试扩展至73项，73/73 PASS（33.6秒）。新增30项multi-prepare负向测试，覆盖授权缺失、执行及超时授权冲突、错误内核、复制内核、输出目录隔离、启动参数缺失及重复、APIC与runtime probe约束，以及其他故障模式冲突。全部受保护产物SHA256保持不变。

##### Phase 5.2.12：独立启动页认领状态机（PASS）

- 新增StartupSlotClaims，将logical ID、APIC ID、物理启动页地址、SIPI向量及独立TrampolineClaim绑定。
- 支持最多7个AP同时持有独立启动页认领，拒绝跨槽位地址、错误APIC ID、重复认领及未经验证的所有权请求。
- 未发布启动页仅在原始载荷恢复成功后允许释放逻辑认领；恢复失败永久隔离。已发布、停驻及启动结果不确定的页面禁止释放或重新认领。
- 新增宿主机测试ap-startup-slot-claims-test，与既有ap-trampoline-claim-test共同通过（3.0秒）。
- 当前仅完成认领状态机验证，尚未接入多AP实际内存写入或启动执行。

##### Phase 5.2.12：独立启动页实际写入与恢复（PASS）

- 新增multi-memory专项模式，必须显式获得startup、multi-prepare及multi-memory三项打包授权，输出限定于独立multi-memory目录。
- 所有目标AP启动页先完成独立认领，再同时写入两组互补全页测试数据，检查跨槽位隔离及未使用页面完整性，最后恢复原始GRUB载荷并释放未发布认领。
- multi-memory专项镜像构建通过（21.5秒），QEMU BIOS Desktop/Headless 1/2/4/8 vCPU矩阵8/8 PASS（21.0秒）。两个单核场景拒绝写入，六个多核场景分别验证1、3、7个独立启动页。
- 最新代码multi-prepare镜像重新构建通过（16.1秒），QEMU回归8/8 PASS（21.1秒），所有场景明确拒绝multi-memory写入授权。
- 本轮两个专项矩阵合计16/16 PASS，PMM统计及原始载荷保持不变，零地址未映射，所有CPU启动资源保持未发布，BSP维持唯一可调度CPU。
- 正式内核、正式ISO及单AP专项内核SHA256保持不变。
- 下一阶段将七个独立trampoline二进制与各AP私有栈、GDT/TSS、异常IDT及StartupContext绑定，并进行未发布上下文准备及回收验收。

- AP启动打包隔离测试扩展至98项，98/98 PASS（52.8秒）。新增25项multi-memory授权负向测试，全部受保护内核及镜像SHA256保持不变。

##### Phase 5.2.12：独立 trampoline 二进制嵌入（PASS）

- 专项内核构建通过（19.5秒），七个独立trampoline版本均已嵌入ELF，每个3584字节，共25088字节。
- Multiboot2头保持文件偏移0x1000，七页低地址载荷完整保留，grub-file校验通过。
- 七个版本互不相同，第一个版本与已通过单AP执行验收的trampoline逐字节一致。
- 组合SHA256：10fe5cfba7322d22e67a3bd2127588876c69c854dedc2d82ef50395c268444b8。
- 下一步完成独立上下文准备及未发布资源回收，暂不发送IPI。

##### Phase 5.2.12：多AP独立未武装上下文准备（PASS）

- 新增multi-context模式，要求startup、multi-prepare、multi-memory、multi-context四项显式打包授权。
- 每个目标AP独占启动页面、地址对应trampoline、64字节StartupContext、8页内核栈、4页IST栈、私有GDT/TSS及256项异常IDT。
- 所有目标AP资源同时准备，检查栈地址范围、描述符地址及上下文绑定互不冲突，最大临时分配84页私有栈。
- 实际启动页内的上下文始终保持Empty，验证完成后恢复原始GRUB载荷、释放未发布认领并回收私有栈，PMM统计恢复初始值。
- 专项内核编译通过（14.1秒），镜像构建通过（22.9秒），QEMU BIOS Desktop/Headless 1/2/4/8 vCPU矩阵8/8 PASS（20.7秒）。两个单核场景安全拒绝，六个多核场景分别完成1、3、7个独立上下文准备。
- 所有场景未发布启动资源、未发送INIT/SIPI，BSP维持唯一可调度CPU。正式产物及单AP专项内核SHA256保持不变。
- 下一步完成已有只读及内存模式回归、multi-context打包隔离测试，再实施逐核真实启动与永久资源保留。

- 最新multi-context代码的前序模式回归全部通过：multi-prepare镜像构建22.1秒，QEMU 8/8 PASS（20.8秒）；multi-memory镜像构建23.0秒，QEMU 8/8 PASS（21.0秒）。
- 三种多AP专项模式累计24/24 PASS，旧模式均明确拒绝上下文准备授权，正式产物与单AP专项内核保持不变。

- AP启动打包隔离测试扩展至127项，127/127 PASS（85.8秒）。新增29项multi-context负向测试，全部受保护内核及镜像SHA256保持不变。
- 下一阶段实施独立目标AP的INIT/SIPI发送状态机，保留现有单AP接口及固定向量限制，新增多AP专用发送接口，禁止广播、重复启动及不确定投递后的重试。

##### Phase 5.2.12：多AP定向IPI投递策略（宿主机PASS）

- 新增MultiIpi::Policy，按logical ID和APIC ID独立记录INIT/SIPI投递状态，使用0x70至0x76独立启动向量。
- 拒绝未发布资源、错误目标、广播目标、错误投递顺序及失败后重试。
- ap-multi-ipi-policy-test宿主机测试通过（2.7秒），覆盖1至8 CPU拓扑及独立投递失败处理。
- 当前仅完成软件策略验证，尚未接入实际多AP ICR投递。

##### Phase 5.2.12：多AP逐核真实启动与独立停驻（QEMU PASS）

- 新增multi-execute独立专项模式，要求startup、multi-prepare、multi-memory、multi-context、multi-execute五项显式打包授权。
- 所有目标AP先完成独立永久资源准备与验证，再进入不可逆发布阶段；逐核武装对应上下文，使用独立SIPI向量0x70至0x76。
- AP真实进入64位模式并验证私有GDTR、IDTR、TR、CS、SS、CR3、RSP、IF及忙状态TSS描述符，随后执行CLI/HLT永久停驻，不访问BSP调度器、分配器或设备服务。
- 专项内核无警告编译通过（12.9秒），镜像构建通过（23.1秒），最小Headless 2 vCPU场景通过（3.0秒）。
- 完整QEMU BIOS Desktop/Headless 1/2/4/8 vCPU矩阵8/8 PASS（21.7秒），两个单核场景安全拒绝，六个多核场景依次启动并停驻1、3、7个AP。
- 两个8核场景串口日志均明确记录七次INIT、七次SIPI及槽位1至7独立描述符激活与停驻，STARTED=8、PARKED=7、UNCERTAIN=0、SCHEDULABLE=1。
- 最大84页私有栈及七个独立启动页保持永久占用，先前停驻AP的上下文保持完整，BSP后台进程执行与回收正常。
- 正式内核、正式ISO及单AP专项内核SHA256保持不变。
- 当前通过的是受控QEMU环境下真实多AP启动与停驻，并非生产环境SMP调度。尚需完成最新代码的前序模式回归、multi-execute打包负向测试及多AP中途握手失败资源保留验收。

- 最新真实多AP执行代码的前序模式回归全部通过：multi-prepare构建22.5秒、QEMU 8/8 PASS（20.9秒）；multi-memory构建22.3秒、QEMU 8/8 PASS（21.4秒）；multi-context构建24.7秒、QEMU 8/8 PASS（21.2秒）。
- 四种多AP专项模式完整矩阵合计32/32 PASS。前三种模式均明确拒绝真实AP启动，STARTED=1、PARKED=0、UNCERTAIN=0、SCHEDULABLE=1。

- AP启动打包隔离测试扩展至162项，162/162 PASS（165.7秒）。新增35项multi-execute负向测试，全部受保护内核及镜像SHA256保持不变。

#### Phase 5.2.13：多AP中途握手超时及资源保留（实施中）

- 新增独立multi-timeout专项模式，计划在逐核启动过程中选择第二个AP注入握手超时；仅有一个AP的场景选择第一个AP。
- 真实发送目标AP的INIT，故意不发送SIPI，使用实际PIT计时触发100 ticks握手超时。
- 验证此前已停驻AP保持正常状态，故障AP进入StartupUncertain，后续AP保持Discovered且不再启动。所有已发布启动页、上下文及私有栈永久保留，BSP后台服务继续运行。

##### Phase 5.2.13：多AP中途握手超时及资源保留（QEMU PASS）

- 新增multi-timeout专项模式，要求六项显式打包授权，与正常multi-execute使用不同启动参数及输出目录。
- 专项内核构建通过（17.2秒），镜像构建通过（15.8秒）。针对WSL文件替换后偶发访问失败，增加fsync、最终内容逐字节验证及最多5秒的特定文件不存在错误重试；不跳过grub-file校验。本次构建实际重试次数为0，底层文件系统异常原因尚未确定。
- QEMU BIOS Desktop/Headless 1/2/4/8 vCPU完整矩阵8/8 PASS（34.8秒）。
- 单核场景TARGET=0、STARTED=1、PARKED=0、UNCERTAIN=0；双核场景TARGET=1、STARTED=1、PARKED=0、UNCERTAIN=1；四核及八核场景TARGET=2、STARTED=2、PARKED=1、UNCERTAIN=1。所有场景SCHEDULABLE=1。
- 两个8核场景均确认第一个AP正常启动与停驻，第二个AP实际发送INIT但故意不发送SIPI，真实PIT握手截止时间到达后记录StartupUncertain；槽位3至7保持Discovered及未武装状态。
- 全部已发布启动页、上下文、描述符及私有栈保持占用，拒绝回滚或释放，BSP后台进程执行及回收正常。
- 本次仅覆盖INIT后未发送SIPI的超时，不代表SIPI已发送后的迟到AP场景已经通过。
- 下一步完成multi-timeout打包负向测试及最新代码正常模式回归，再评估Phase 5.2剩余边界并进入后续SMP同步基础设施。

- AP启动打包隔离测试扩展至199项，199/199 PASS（157.9秒）。新增37项multi-timeout负向测试，全部受保护内核及镜像SHA256保持不变。

- 最新multi-timeout代码的全部前序模式回归通过：multi-execute构建17.4秒、QEMU 8/8 PASS（22.3秒）；multi-context构建22.8秒、QEMU 8/8 PASS（21.5秒）；multi-memory构建20.1秒、QEMU 8/8 PASS（21.1秒）；multi-prepare构建20.7秒、QEMU 8/8 PASS（21.3秒）。
- 最新代码五种多AP专项模式矩阵合计40/40 PASS，正常执行模式没有触发超时注入，前三种准备模式仍未发送INIT/SIPI。正式产物与单AP专项内核SHA256保持不变。

#### Phase 5.2 最终阶段验收（限定范围 PASS）

- 最新代码单AP execute 构建24.2秒、QEMU 8/8 PASS（21.9秒）；timeout 构建16.9秒、QEMU 8/8 PASS（36.0秒）；preparation 构建15.8秒、QEMU 8/8 PASS（21.1秒）。
- 单AP三个模式24/24 PASS，多AP五个模式40/40 PASS，累计64/64运行场景通过。打包隔离负向测试199/199 PASS。
- 默认正式AMD64内核构建通过（16.1秒），Multiboot2验证通过，不包含AP启动专项日志标记。
- 在受控SeaBIOS QEMU环境中，已完成独立低地址启动资源、定向INIT/SIPI、AP Long Mode、私有GDT/TSS/IDT、逐核启动、安全停驻、实际PIT超时及已发布资源保留验收。
- 最大验证规模为8个vCPU，其中BSP正常执行，7个AP独立停驻。所有场景可调度CPU数量仍为1。
- 保留限制：正式内核AP启动、UEFI AP启动、真实硬件、SIPI发送后的迟到AP验证、跨核并发及多核调度尚未完成。现有专项镜像不得部署为生产系统。
- Phase 5.2限定目标完成，进入Phase 5.3 SMP并发基础建设。现有AP停驻模式及BSP-only正式运行行为保持不变。

### Phase 5.3：SMP并发基础（实施中）

实施顺序：
1. 审查现有原子操作、中断保存恢复及共享资源访问边界。
2. 建立freestanding原子操作、SpinLock、IRQ save/restore和锁顺序基础设施，验证内存序、互斥及中断状态恢复。
3. 建立每CPU当前上下文访问机制，明确BSP与AP各自运行资源及上下文所有权。
4. 建立地址空间活动CPU集合，以及地址空间切换期间的同步协议。
5. 建立定向运行时IPI及有界跨核确认机制，使用独立于启动IPI的运行时向量与授权策略。
6. 建立TLB shootdown及页表修改、物理页面回收之间的同步边界。未取得必要跨核确认时禁止回收可能仍被访问的页面。
7. 在独立SMP专项镜像中执行真实多CPU并发测试，不提前允许AP进入现有进程调度器、PMM、Heap、设备驱动或系统服务。
8. 完成宿主机测试、QEMU并发验收、故障隔离及正式单核运行回归，然后才进入Phase 5.4。

#### Phase 5.3.1：原子操作与锁基础设施（宿主机PASS，内核专项验收待完成）

- 新增kernel/sync/atomic.h，提供自然对齐的32/64位无符号原子类型，编译期要求always-lock-free，明确relaxed、acquire、release及acq_rel内存序，不允许复制或移动原子对象。
- 新增kernel/sync/spinlock.h，采用test-and-test-and-set、PAUSE等待、CAS acquire获取及release store释放策略，提供不可复制、不可移动的RAII SpinGuard。当前不保证FIFO公平性，不支持递归或NMI安全。
- 新增kernel/sync/irq_spinlock.h，复用现有X86中断状态接口，先保存并关闭本地中断，再获取跨核锁；析构时先释放锁，再恢复原始中断状态。禁止持锁迁移、阻塞或等待跨核确认。
- 新增kernel/sync/lock_order.h，明确初始锁层级：CPU registry(10)、scheduler(20)、address space(30)、physical memory(40)、kernel heap(50)、device(60)、service(70)。此层级当前为待集成策略，不代表已有子系统已满足顺序约束；发现实际调用关系冲突时必须重新审查，不得强行套用。
- LockOrderTracker支持检查非法rank、重复获取、递归、逆序获取、非LIFO释放及持锁阻塞限制。Tracker必须由单个执行上下文独占，暂未与SpinLock自动绑定。
- 首次宿主机并发测试7/7 PASS（4.8秒）：32/64位原子操作、10万次acquire/release发布确认、1/2/4/8线程分别完成5万/10万/20万/40万次原子递增和锁保护更新，合计75万次；临界区占用互斥检查及锁顺序负向测试全部通过。
- 现有process64仍使用单核全局running状态及局部中断保护；PMM、Heap、VMM及设备服务尚未完成跨核同步改造。关闭本地中断不等于跨核互斥。
- 上述宿主测试不执行特权CLI/POPFQ指令，不能证明真实内核IRQ状态恢复或AP并发执行。后续必须通过独立QEMU SMP专项验证，不改变已通过的AP启动停驻模式。

- 已将smp-sync-test及smp-sync-freestanding-test纳入tests/x86_64/Makefile。两项目标通过（合计3.6秒），宿主并发测试再次7/7 PASS。使用正式AMD64 freestanding编译约束及-Werror编译同步基础设施，通过nm -u确认不存在未解析运行时依赖。
- VMM当前active_directory()直接读取本地CR3，但destroy()只检查调用CPU是否正在使用目标地址空间；unmap()只执行本地INVLPG后回收空页表。后续必须建立跨核活动集合、切换与失效协议，不能直接将现有destroy/unmap作为SMP安全接口。

#### Phase 5.3.2：每CPU当前上下文存储（宿主机PASS）

- 新增kernel/platform/cpu_local_context.h，独立于BSP拥有的CPU启动状态表，提供固定8槽、64字节对齐的Context存储及不可逆release/acquire发布协议。
- 每个Context保存逻辑CPU ID、APIC ID、当前地址空间目录、当前执行上下文及私有锁顺序Tracker。已发布身份不可修改，活动字段仅由所属CPU访问。
- 拒绝非法目录地址、越界逻辑CPU、重复发布及持有已跟踪锁时切换上下文。当前尚未将Tracker与实际锁自动绑定。
- cpu-local-context-test宿主机验收3/3 PASS（3.2秒），包括八个独立线程共80万次上下文更新及锁顺序跟踪。
- 当前仍未绑定实际CPU身份或GS base，不代表已有调度器完成per-CPU改造。现有IRQ入口、Ring3 ABI及正式单核调度行为保持不变。

- 新增cpu_local_access64.h，优先通过CPUID 0x1F/0x0B获得完整APIC ID，传统8位ID回退要求本地APIC启用且未进入x2APIC模式。通过固定8槽已发布身份扫描定位所属CPU上下文，拒绝重复身份。
- cpu-local-access-test及smp-sync-freestanding-test均通过（3.0秒），未发现未解析运行时依赖。当前实际CPU身份读取尚未经过QEMU内核专项验证。
- 暂不引入GS base/SWAPGS，避免改变现有Ring3与中断入口约定。待多核调度阶段再评估低开销的每CPU访问路径。

#### Phase 5.3.3：地址空间活动CPU集合与失效代次协议（宿主机PASS）

- 新增kernel/memory/address_space_activity.h，使用独立SpinLock保护最多8个CPU的地址空间活动位图、失效代次、待确认位图及不可逆退休状态。
- 地址空间切换采用先保留目标成员资格、实际切换CR3并完成本地必要失效、最后移除旧地址空间成员资格的保守协议。切换期间允许同一CPU同时计入两个地址空间，避免遗漏失效目标。
- begin_invalidation冻结成员集合，拒绝并发加入、退出及重复发起失效操作。确认必须匹配目录、generation及待确认CPU；拒绝过期、重复、错误目标确认。
- 未完成确认时禁止结束失效及退休地址空间，不提供强制完成接口。页表修改、CPU身份验证、真正TLB失效与物理页回收仍需外部协议保证。
- address-space-activity-test宿主机4/4 PASS，包含8线程、10000轮失效及80000次并发确认；freestanding编译及未解析运行时依赖检查通过，两项目标合计3.3秒。
- 当前未修改正式VMM的activate/destroy/unmap接口，尚未执行跨核IPI或实际远端TLB失效。共享内核映射及Global页失效不属于当前私有地址空间协议的已验证范围。

#### Phase 5.3.4：运行时定向IPI编码（宿主机PASS）

- 新增kernel/platform/runtime_ipi.h，预留0xE0运行时探测向量及0xE1 TLB失效向量，静态检查与现有MSI/MSI-X、LAPIC时钟、系统调用及spurious向量的冲突。
- 仅允许xAPIC物理定向、固定投递、边沿触发的运行时IPI，拒绝广播、非法APIC ID、自发送、未就绪目标及任意其他向量。不复用INIT/SIPI启动IPI状态机。
- runtime-ipi-test宿主机验收4/4 PASS（2.5秒），覆盖稀疏目标ID、全部非授权向量、非法目标及ICR投递状态检查。
- 当前仅完成编码策略，未安装真实运行时中断门、未写入ICR、未执行跨核确认。下一步建立独立SMP专项构建和AP运行时中断环境。

#### Phase 5.3.5：独立SMP专项构建与授权（实施中）

- 新增smp_fixture_authorization.h，要求同时存在唯一且完整的yuanxiangos.ap_startup=smp-sync和yuanxiangos.smp_acceptance=1两个参数，拒绝重复、畸形及原有八种AP启动模式。
- 修复授权解析器初次编译失败后，宿主机授权测试28/28 PASS（2.5秒），保持-Werror编译要求。
- 新增SMP_FIXTURE=1构建模式，要求AP_STARTUP_FIXTURE=1、AP_MULTI_FIXTURE=1及独立OUT=build/smp-sync/x86_64，继续要求显式ACPI_QEMU_FIXTURE=1。
- SMP专项当前仅解析授权并报告状态，禁止启动AP及跨核执行。package_iso.py暂时拒绝所有SMP专项内核及SMP启动授权，Python语法检查通过。
- 首次专项构建完成C++编译、汇编及ELF链接，但在fix_ap_multi_elf_layout.py阶段被原有专用路径白名单拒绝（13.5秒），完整构建尚未通过。此拒绝符合原有安全隔离设计，不应通过删除路径检查或跳过ELF验证解决。
- 下一步扩展ELF布局修正与Multiboot2验证的精确路径授权，区分已存在的multi-AP内核和独立SMP内核，并重新执行完整构建及正式产物隔离验证。

- ELF布局修正脚本及Multiboot2验证脚本已增加独立SMP内核精确路径白名单，布局修正同时验证SMP标记与构建路径一致，不放宽正式内核及单AP专项内核保护。
- test_smp_build_isolation.py通过（13.2秒）：6项受保护路径拒绝、4项非法构建配置拒绝、专项标记隔离及20个受保护产物SHA256不变。
- 首次独立SMP内核完整构建通过，Multiboot2头文件偏移0x1000，低地址载荷文件偏移0xC1000，物理地址0x70000，大小28672字节。最终ELF内容验证及grub-file校验通过，实际路径访问重试次数0。
- 当前SMP内核仍仅具备授权解析及报告能力，尚未启动AP，未开放ISO打包。

- 新增--allow-smp-sync独立打包授权，要求startup、multi-prepare、multi-memory、multi-context、multi-execute及smp-sync六项显式授权，禁止与单AP执行或任何AP超时授权混用。
- SMP镜像仅允许使用build/smp-sync/x86_64/kernel.bin，输出限定于build/runtime-acceptance/smp-sync/desktop.iso及headless.iso。两个GRUB内核启动入口必须包含唯一且完整的双重SMP授权参数。
- 新增sdk/build/build_smp_sync_images.py，Desktop/Headless镜像首次构建及打包验证通过（16.5秒），每个镜像包含7个应用，20个现有正式及AP专项产物SHA256保持不变。
- 下一步先验证SMP专项打包负向隔离及仅授权运行基线，再开放AP并发执行。当前不能宣称已实现SMP运行时功能。

- test_smp_package_policy.py打包隔离测试38/38 PASS（10.1秒），覆盖六项打包授权缺失、内核身份不匹配、复制内核、错误输出路径、冲突授权及两个启动入口中的双重参数校验。23个受保护内核及镜像SHA256保持不变。

- 独立SMP授权基线QEMU BIOS Desktop/Headless 1/2/4/8 vCPU矩阵8/8 PASS（20.9秒）。所有场景成功识别双重授权，仍禁止发布启动资源及INIT/SIPI发送，STARTED=1、PARKED=0、UNCERTAIN=0、SCHEDULABLE=1，BSP后台任务及回收正常。
- 原有AP启动打包隔离完整回归199/199 PASS（121.1秒）。新增SMP打包授权未破坏现有八种AP启动专项模式的打包限制。

#### Phase 5.3.6：真实多CPU同步专项（实施中）

- 首先在独立SMP内核中验证AP私有上下文、实际跨核原子操作、SpinLock竞争及IRQ状态恢复，然后再接入运行时IPI及TLB失效。
- AP启动确认与并发工作授权必须分离。所有目标AP首先完成私有描述符激活及启动握手，再进入有界专项等待区；只有BSP确认全部启动成功后才发布并发工作命令。
- 使用独立原子工作门控，区分Waiting、Running、Completed及Aborted。未获工作授权的AP不得访问共享测试负载；发生超时后不得重新发布工作，不回收任何可能被AP访问的资源。
- AP不得访问普通调度器、PMM、Heap、设备驱动或系统服务，不从AP输出共享串口日志。全部测试结果通过静态共享结果区交由BSP验证和报告。
- 并发专项结束后所有AP重新进入CLI/HLT永久停驻，BSP仍是唯一可调度CPU。

- 新增smp_work_gate.h一次性并发工作门控，使用独立到达、完成及失败原子位图，必须全部目标CPU到达后才能发布Running，全部参与者完成后才能发布Completed。
- smp-work-gate-test宿主机7/7 PASS，覆盖正常生命周期、部分启动失败、运行中失败及1/2/4/8线程结果发布；freestanding编译及未解析依赖检查通过，两项目标合计3.2秒。
- Aborted不代表所有CPU已经停止执行，不得据此释放任何已发布资源。

- 新增smp_sync_worker.h专项工作负载，每CPU执行10000次原子递增和嵌套锁保护更新，验证实际CPU身份、私有上下文、IRQ保存恢复及锁顺序，使用有界锁竞争等待，不允许强制解锁。
- smp-worker-freestanding-test通过（2.6秒），无编译警告及未解析运行时依赖。下一步接入独立SMP启动路径，进行实际QEMU并发验收。

- 已将实际并发负载接入独立YUANXIANGOS_SMP_FIXTURE构建。AP完成私有描述符激活及启动握手后进入工作门控，BSP必须确认全部AP启动成功才发布Running。原有非SMP专项仍直接永久停驻。
- 首次集成构建及隔离验证通过（14.4秒），Multiboot2头偏移0x1000，低地址载荷偏移0xC3000，布局修正及grub-file校验通过，20个既有正式和AP专项产物保持不变。发现一处SMP专用分支未使用变量警告，已移除该变量，待重新编译确认。
- 当前真实并发运行尚未验收。下一步更新QEMU断言，验证每CPU实际完成10000次迭代，并检查启动、工作发布、结果确认与最终BSP运行顺序。

- 最新SMP专项镜像构建通过（15.2秒），未再报告ap_multi_timeout_authorized未使用变量警告，20个既有正式及AP专项产物保持不变。
- 首次实际内核同步验收Headless 1/2 vCPU通过2/2（5.1秒）。单核完成10000次更新，双核BSP与AP共同完成20000次更新，CPU身份、私有上下文、IRQ保存恢复、嵌套锁、原子计数及结果发布检查通过。
- 这是YuanxiangOS首次受控QEMU多CPU共享同步负载验收，不代表正式SMP调度、真实硬件或运行时IPI及TLB shootdown已经完成。

##### Phase 5.3.6：真实多CPU同步专项（QEMU PASS）

- QEMU BIOS Desktop/Headless 1/2/4/8 vCPU完整矩阵8/8 PASS（21.3秒），每个CPU完成10000次原子递增和锁保护更新，八个场景合计300000次更新。
- 两个8核场景分别完成七个AP真实启动及80000次共享同步更新，实际CPU身份、私有上下文、IRQ保存恢复、嵌套锁、互斥及所有工作者结果验证通过。
- 所有场景仍保持SCHEDULABLE=1，无StartupUncertain，BSP后台进程执行及回收正常。现有Parked启动状态在SMP专项中表示启动握手完成且不参与调度，不代表工作门控期间AP始终处于HLT。
- 最新实际并发内核的打包隔离测试38/38 PASS（10.7秒），23个受保护产物SHA256保持不变。

#### Phase 5.3.7：运行时IPI及AP私有中断环境（实施中）

- 新增ap_runtime_idt64.h，独立构造256项DPL0中断门，其中253项保持终止型IST1保护，0xE0、0xE1及0xFF使用专用返回型中断门。
- ap-runtime-idt64-test宿主机3/3 PASS（1.0秒），验证处理入口、全部256项门编码及独立IDT存储。
- 下一步增加独立寄存器保存/恢复入口、AP本地LAPIC初始化、LVT屏蔽及真实定向IPI确认。不得将AP运行时IPI交给现有BSP设备IRQ或调度器处理。

- 新增ap_runtime_interrupt64.asm独立运行时IPI入口。初次NASM编译因外部C++函数32位相对重定位诊断失败，采用与现有interrupt_entry64.asm一致的-w-reloc-rel-dword参数后通过（2.5秒），保留其他-Wall/-Werror检查。
- objdump确认0xE0及0xE1入口均完整保存和恢复15个通用寄存器、16字节SysV调用前栈对齐、CLD、R_X86_64_PC32分发函数重定位及IRETQ；0xFF spurious入口直接IRETQ，不发送EOI。
- 新增runtime_ipi_mailbox.h单生产者单接收者邮箱，使用release/acquire发布与确认，限制单个未完成请求、generation匹配及超时永久废弃。迟到确认不能恢复已废弃邮箱的使用权限。
- runtime-ipi-mailbox-test宿主机3/3 PASS，包含100000次并发请求确认；freestanding编译及未解析运行时依赖检查通过，两项目标合计1.6秒。
- 当前尚未链接运行时IPI汇编入口、激活AP运行时IDT或发送真实运行时IPI。

- 新增smp_local_apic.h，提供专项CPU本地xAPIC身份验证、LVT屏蔽、定向ICR投递、ISR验证及EOI确认，不修改IOAPIC路由及BSP设备中断统计。
- smp-worker-freestanding-test通过（2.8秒），未发现未解析运行时依赖。现有ApicProbe已确认LAPIC物理地址、Supervisor可写identity mapping及MMIO资源安全性，后续由BSP再次验证并发布该地址。

- 已完成独立AP运行时IDT、LAPIC初始化、0xE0/0xE1汇编入口、C++中断分发及每CPU请求邮箱的集成。仅YUANXIANGOS_SMP_FIXTURE构建包含上述运行时路径。
- BSP计划向每个AP发送16轮定向0xE0探测IPI，要求实际ISR、EOI及邮箱generation确认全部成立。当前0xE1仍明确拒绝，不执行TLB失效。
- 独立SMP内核完整编译及链接通过（20.4秒），Multiboot2头偏移0x1000，低地址载荷偏移0xC4000，28672字节启动区域布局校验通过。20个受保护正式及AP专项产物保持不变。
- 当前真实运行时IPI尚未完成QEMU验收。下一步更新运行断言并执行最小1/2 vCPU场景。

- 最新运行时IPI专项镜像构建通过（15.5秒），20个既有正式及AP专项产物保持不变。
- 首次真实运行时IPI验收Headless 1/2 vCPU通过2/2（5.1秒）。单核不发送IPI，双核完成16轮BSP到AP的0xE0定向IPI及实际ISR、EOI、邮箱generation确认。
- 实际串口日志确认同步负载通过后执行IPI阶段，AP接收器随后停止，BSP后台进程执行及回收正常。当前未启用0xE1 TLB失效操作。

##### Phase 5.3.7：运行时定向IPI（QEMU PASS）

- 最新同步及运行时IPI完整QEMU BIOS Desktop/Headless 1/2/4/8 vCPU矩阵8/8 PASS（21.4秒）。每种启动模式分别完成0、16、48、112次定向IPI确认，全部场景合计352次确认及300000次同步更新。
- 两个8核场景分别完成七个AP的私有运行时IDT、本地LAPIC初始化及112次0xE0定向IPI、ISR、EOI和generation确认。所有AP接收器随后关闭中断，BSP维持唯一可调度CPU，后台进程执行及回收正常。
- 最新SMP打包隔离38/38 PASS（10.3秒），23个受保护产物SHA256保持不变。
- 当前验证范围为BSP向AP发送固定运行时IPI，不代表任意CPU间通用IPI、跨核调度唤醒或TLB shootdown已经实现。

#### Phase 5.3.8：真实跨核TLB shootdown（实施中）

- 使用独立VMM地址空间、专属旧数据页和新数据页，保持原有正式VMM公开ABI不变。
- 在所有参与CPU完成旧映射读取及活动成员资格登记之前，不允许替换PTE。
- 冻结全部活动CPU集合后原子替换现有4KiB叶表项，不调用会自动回收中间页表的unmap接口。
- 通过本地INVLPG及0xE1定向IPI执行远端失效；中断处理确认必须对应当前目录、测试地址与请求代次，并验证失效后的实际读取结果。
- 未取得全部确认时保留旧数据页、新数据页、测试目录及全部中间页表，不允许强制回收。成功后所有CPU切回原始CR3并确认退出活动集合，再由BSP独占执行资源回收。
- 初始验收仅支持四级页表、非Global页、PCID关闭及专属私有地址空间，不覆盖共享内核映射的通用失效。

##### Phase 5.3.8：真实跨核TLB shootdown（正常路径QEMU PASS）

- 新增tlb_leaf_transition.h及smp_tlb_fixture.h，实现独立私有地址空间、旧映射预热、活动CPU集合冻结、64位PTE原子替换、BSP本地INVLPG及AP远端0xE1 INVLPG、实际新映射读取、EOI及邮箱代次确认。
- 首次双核验收失败，诊断定位到远端IPI等待确认阶段。最终发现Makefile.x86_64未加载smp_runtime_ipi.d，导致AP中断处理程序仍使用拒绝E1的旧目标文件。已补充专项依赖加载，重新编译后双核验收通过，并通过make -W模拟头文件变更验证增量编译依赖。
- 修复后完整QEMU BIOS Desktop/Headless 1/2/4/8 vCPU矩阵8/8 PASS（21.4秒）。合计300000次同步更新、352次E0探测确认、22次E1远端TLB失效确认及30次参与CPU本地映射失效操作（含8次BSP本地失效）。
- 两个8核场景分别完成全部七个AP远端失效确认，并验证所有参与CPU恢复原CR3、退出活动集合及私有资源回收。SCHEDULABLE=1、UNCERTAIN APS=0，BSP后台进程执行及回收正常。
- PTE替换宿主机4/4、地址空间活动协议4/4及freestanding未解析依赖检查均通过（3.6秒）。SMP打包隔离38/38 PASS（8.4秒），23个受保护产物保持不变；专项构建20个受保护产物保持不变。
- 当前正常路径已验收，但远端确认缺失后的资源保留尚需独立故障注入验证。正式PMM/VMM并发化、通用跨核调度、共享内核映射失效、PCID及真实硬件验收尚未完成。

- 强化资源生命周期验收：每次TLB专项必须精确分配6个物理页（2个数据页、1个PML4及3个私有下级页表），全部CPU退出后必须恢复原PMM统计。最新完整QEMU矩阵8/8 PASS（21.6秒）。
- 增量构建自动回归通过（17.1秒），验证4个相关头文件均可触发smp_runtime_ipi.cpp重新编译，无变化基线不触发编译。20个受保护产物保持不变。

#### Phase 5.3.9：TLB确认超时及资源保留（实施中）

- 使用现有独立SMP专项内核及第三项显式启动授权yuanxiangos.smp_tlb_timeout=1，增加独立打包授权--allow-smp-tlb-timeout及专用输出目录build/runtime-acceptance/smp-sync/tlb-timeout。
- 仅在最后一个AP的E1请求发布后故意不发送IPI，验证有界等待超时，不模拟成功确认，不允许重试或强制回收。
- 验收要求此前所有目标实际完成失效、最后一个目标仍处于待确认集合、邮箱永久废弃、活动集合拒绝结束及退休、6个物理页全部保留、所有参与CPU恢复原CR3、AP接收器停止及BSP后台任务正常运行。
- 本专项模拟请求未投递，不表示已经覆盖真实硬件丢失中断、迟到IPI或AP失联。

##### Phase 5.3.9：TLB确认超时及资源保留（QEMU PASS）

- 新增严格第三重启动授权yuanxiangos.smp_tlb_timeout=1及独立打包授权--allow-smp-tlb-timeout，宿主机授权测试通过。超时镜像仅允许输出至build/runtime-acceptance/smp-sync/tlb-timeout目录。
- 新增build_smp_tlb_timeout_images.py及test_smp_tlb_timeout_qemu.py，专项打包通过（6.9秒），25个受保护产物保持不变。
- QEMU BIOS Desktop/Headless各2/4/8 vCPU完整故障矩阵6/6 PASS（23.5秒）。每场景故意不投递最后一个AP的E1请求，其余AP分别完成0/2/6次真实远端失效确认，合计16次成功远端确认及6次未投递请求。
- 所有场景均达到100个实际PIT中断计数期限，未完成邮箱永久废弃，活动集合保留待确认CPU且拒绝结束及退休。每场景保留全部6个物理页（24 KiB），原始CR3恢复、AP接收器停止及BSP后台进程执行回收均通过。
- 相同内核的正常SMP矩阵回归8/8 PASS（21.8秒），没有出现任何超时专项执行标记，正常路径的6个物理页完整回收检查仍成立。
- 扩展SMP打包隔离54/54 PASS（12.7秒），25个受保护产物SHA256保持不变。
- 本故障注入验证的是请求主动未投递后的保守恢复，不代表已验证真实硬件中断丢失、迟到中断或CPU永久失联。

### Phase 5.3阶段验收结论（限定范围完成）

- AMD64原子操作、SpinLock、IRQ保存恢复、锁顺序跟踪、CPU本地上下文、地址空间活动集合、运行时IPI及私有地址空间TLB shootdown基础均已有宿主机或独立QEMU专项验收记录。
- 正常路径8/8和确认超时路径6/6全部通过。运行时同步及远端TLB失效专项覆盖最多8个QEMU vCPU。
- 修复SMP专项增量编译头文件依赖遗漏，四项自动依赖回归通过。
- 正式系统仍以BSP为唯一可调度CPU。不得将本阶段验收解释为生产级SMP、通用并发PMM/VMM、跨核任务迁移或真实硬件支持已经完成。

### Phase 5.4：多核调度及FPU/SIMD上下文（实施中）

- 首先审查当前process64、GDT/TSS、IRQ、系统调用、CR3切换、进程生命周期及FPU/SIMD策略，明确所有BSP专属状态和隐式单核假设。
- 优先建立每CPU调度状态、任务独占运行所有权和明确的上下文切换契约，再逐步引入受控AP任务执行。禁止直接打开全部CPU调度权限。
- 正式共享PMM/VMM、Heap、进程资源及设备服务尚未经并发化验证，初期AP测试负载不得调用这些普通路径。
- FPU/SIMD先采用可验证的保守保存恢复策略，依据CPUID和控制寄存器状态选择受支持的上下文格式；在明确XSAVE能力及状态大小之前，不启用AVX扩展状态。
- 保留既有BSP运行路径、Desktop/Headless能力及正式镜像隔离。所有阶段必须先通过基础宿主机测试，再进入独立QEMU多核运行验收。

#### Phase 5.4.1：调度器单核假设审查及每CPU调度基础（实施中）

- 当前AMD64 Manager公开ABI包含16个进程槽，每进程最多256个自有物理页，用户栈和内核栈各4页，默认时间片5 ticks。现有全局running及cursor仍属于BSP独占调度状态。
- CPU运行表容量为8，Parked AP不属于scheduler-online CPU。不得将AP启动成功直接转换为调度授权。
- 第一阶段建立固定容量每CPU运行队列及统一任务所有权协议，明确Ready/Running/Blocked/Terminal状态转换、唯一运行CPU、任务代次和迁移边界。初始实现优先使用单个短时调度锁保证正确性，暂不引入复杂无锁队列或跨队列多锁竞争。
- 任务只有在原CPU完成上下文保存并退出运行状态后才允许迁移。禁止运行中迁移、重复入队、过期唤醒、重复执行及仍有CPU引用时销毁任务。
- 调度状态机首先通过宿主机并发测试，不直接绑定正式Manager的进程槽和资源生命周期。汇编返回上下文、TSS、CR3和用户态FPU/SIMD策略必须分别验证后再集成。

- 实际代码审查确认：process64.cpp使用全局slots、running、next_pid、cursor和interactive_scheduling；interrupt_entry64.asm使用全局process_kernel_rsp保存内核返回栈；gdt64.cpp的set_kernel_stack只更新BSP的TSS.RSP0。
- UserContext为144字节，InterruptFrame为176字节，保持现有汇编偏移及用户态ABI不变。继续保留CR0.TS限制及FNINIT触发vector 7的负向测试。
- 新增独立Stopping过渡态，原CPU完成上下文保存、CR3恢复及退出私有栈之后，才允许发布任务最终状态。
- 第一版调度队列使用固定容量数组及单个短时SpinLock，支持最多8个CPU和16个任务。使用任务槽generation、dispatch代次和等待代次拒绝过期请求。
- 禁止运行中迁移、重复入队及未完成上下文退出时回收任务。当前不修改正式Manager、汇编返回栈或BSP TSS实现。

- 新增kernel/process/smp_scheduler.h，实现固定容量每CPU FIFO运行队列、独占运行所有权、Stopping过渡态、Ready任务迁移、CPU亲和性、等待代次及任务槽生命周期代次。
- smp-scheduler-test首次宿主机验收7/7 PASS（4.7秒），1/2/4/8线程分别完成10000/20000/40000/80000次独占dispatch，合计150000次。任务容量、FIFO轮转、重复执行拒绝、过期句柄、重复唤醒和运行中迁移拒绝检查通过。
- 当前迁移操作已通过生命周期及并发工作结束后的测试，尚未验证迁移与dispatch同时竞争。下一步补充真实并发迁移压力测试、唤醒竞争测试及freestanding依赖检查。

- 调度元数据并发迁移压力测试通过，最新宿主机验收8/8 PASS（3.5秒）。新增8个调度工作线程及独立负载均衡线程，共完成80000次额外dispatch及32549次成功迁移。累计230000次独占dispatch，未发现重复运行、队列任务丢失或Running/Stopping期间非法迁移。
- 下一步验证多个唤醒者同时竞争同一等待代次，以及唤醒与任务终止之间的原子状态转换。通用事件注册和防止丢失唤醒仍属于Phase 5.5范围。

##### Phase 5.4.1：每CPU调度元数据基础（宿主机PASS）

- 最新smp-scheduler-test验收10/10 PASS，连同freestanding编译和未解析运行时依赖检查共耗时3.9秒。
- 完成230000次基础及并发迁移压力dispatch，最新并发均衡测试完成30231次成功迁移。
- 1000次阻塞周期、8000次竞争唤醒全部通过，每个等待代次只有一个成功唤醒者。
- 1000次唤醒与终止竞争全部通过，其中652次先唤醒、348次先终止，最终均进入Terminal状态，无残留队列引用，旧生命周期句柄失效。
- 当前仅完成调度元数据基础。完整防丢失唤醒协议、实际跨核上下文切换、运行时调度IPI及共享资源同步仍待实现。

#### Phase 5.4.2：每CPU架构上下文及内核返回契约（实施中）

- 在不修改当前正式BSP调度行为的前提下，建立独立的每CPU内核返回上下文，消除新专项执行路径对全局process_kernel_rsp的依赖。
- 每CPU返回上下文必须验证所属CPU、独占运行代次、内核栈范围、栈对齐、当前CR3及中断排除状态；拒绝重复进入、错误CPU返回及过期上下文。
- 初步使用受控Ring0任务验证独立内核栈切换与寄存器保存恢复，再进入独立AP Ring3执行及迁移验证。不允许直接复用尚未并发化的正式Manager系统调用路径。

- 新增scheduler_return64.h及scheduler_return64_test.cpp，建立独立每CPU内核返回上下文及56字节SysV AMD64返回帧布局。
- 宿主机验收3/3 PASS（3.1秒），覆盖栈范围、16字节对齐、栈重叠、错误CPU、错误CR3、过期dispatch代次及两阶段返回协议；8线程完成80000次独立返回上下文生命周期。
- 当前仅验证返回元数据，尚未执行实际RSP切换。下一步实现独立汇编入口并验证真实寄存器及私有栈切换。

- 新增scheduler_stack_switch64.asm，使用六个SysV callee-saved寄存器构造56字节返回帧，不依赖全局process_kernel_rsp。返回帧RSP模16等于8，任务栈顶保持16字节对齐。
- 修正返回帧对齐契约后scheduler-return64-test仍为3/3 PASS（2.8秒）。实际汇编栈切换宿主机验收通过（3.3秒），8线程分别使用独立16KiB栈，共完成80000次真实RSP切换，回调返回值、原RSP恢复及栈底保护值全部正确。
- objdump确认保存恢复顺序及实际CALL/RET路径正确，不存在全局返回栈引用。目前尚未验证内核特权级运行、显式寄存器哨兵或跨核任务上下文迁移。

- 最新实际栈切换宿主机验收通过（3.1秒），8线程累计160000次真实栈切换，其中80000次额外验证RBP、RBX、R12-R15六个64位寄存器哨兵，全部保持正确。
- 下一步在现有独立SMP专项中增加Ring0协作式任务栈执行，每CPU拥有独立调度返回上下文及16KiB测试任务栈。正式Manager及用户态ABI保持不变。

#### Phase 5.4：Ring0私有任务栈执行集成
- 新增smp_scheduler_stack_fixture.h，将实际AMD64汇编栈切换与SMP调度元数据、每CPU调度返回上下文及两阶段停止协议结合。
- 每CPU配置独立16KiB静态任务栈，BSP启动前验证页面映射属性；AP不调用普通PMM、Heap或正式进程管理器。每CPU计划执行1000次固定亲和性任务调用，最后验证Terminal状态及元数据回收。
- BSP使用原始32KiB启动栈，AP使用独立32KiB内核栈。执行过程中检查CPU所有权、RSP、CR3、中断状态、返回上下文及栈底保护值。
- 独立SMP Desktop/Headless镜像构建成功（22.3秒），Multiboot2布局及7个应用打包验证通过，20项受保护构建产物保持不变。
- 当前仅确认编译、链接及镜像打包成功，尚未确认QEMU Ring0实际执行通过。下一步将新增四项运行日志作为强制验收条件，覆盖1/2/4/8 CPU双模式矩阵，并重新打包执行TLB超时回归专项。
- 本阶段仍为受控协作式任务栈调用，不等同于可恢复任务上下文、抢占式调度、跨核任务迁移或正式Ring3多核调度。FPU/SIMD上下文隔离尚未完成。

#### Phase 5.4：Ring0私有任务栈实际运行验收通过
- Desktop/Headless、1/2/4/8 CPU完整QEMU BIOS矩阵8/8 PASS（21.8秒），累计30000次实际Ring0任务栈调用、300000次同步更新、352次定向IPI确认、22次远程TLB确认。
- TLB超时独立镜像重新打包成功（8.3秒），25项受保护构建产物保持不变。
- Desktop/Headless、2/4/8 CPU故障注入矩阵6/6 PASS（22.8秒），累计28000次实际Ring0任务栈调用、16次远程TLB确认、6次故意未投递，每组保守保留6个物理页面。
- 两套完整矩阵累计58000次Ring0任务栈调用，所有CPU所有权、调度返回协议、原始RSP/CR3恢复、中断状态、任务终止及元数据回收验收均通过。原有SMP同步、IPI、TLB及后台运行验收未退化。
- 两个验收脚本新增四项强制且唯一的有序SMP-SCHED-STACK标记。Windows环境使用Windows原生Python调用Windows QEMU，避免WSL路径不兼容。
- 当前正式调度仍仅允许BSP。上述验收属于固定CPU亲和性的协作式栈调用，不代表完整任务挂起恢复、跨核迁移、抢占、多核Ring3执行或FPU/SIMD隔离已经完成。

#### Phase 5.4：下一阶段任务上下文挂起与恢复
- 将任务执行上下文与CPU调度返回上下文分离，使任务栈生命周期独立于执行CPU。
- 首先实现AMD64协作式上下文保存与恢复，验证任务局部变量、调用链及callee-saved寄存器在多次挂起后持续有效。
- 再验证受控跨CPU迁移，确保源CPU完成返回并解除所有权后，目标CPU才允许恢复任务，禁止两个CPU同时使用同一任务栈。
- FPU/SIMD上下文及正式用户态调度入口继续保持隔离，待独立验收通过后再逐步集成。

#### Phase 5.4：持久任务整数上下文切换
- 新增scheduler_context_switch64.asm及scheduler_context64.h，实现独立于CPU的持久任务栈上下文。使用56字节SysV AMD64保存帧，保存RBP、RBX、R12-R15及返回地址，不依赖全局返回RSP。
- 新任务通过初始化保存帧进入独立入口；后续恢复从原挂起位置继续执行，而非重新调用任务入口。任务正常返回入口时触发UD2，要求显式交还调度器。
- 宿主机实际汇编验收4/4 PASS（3.1秒）：8个调度线程、16个独立16KiB持久任务栈、160000次协作式挂起与恢复、16次终止交接。每个任务入口仅执行一次，六层递归调用帧、局部变量、累计计算结果、原始RSP及栈底保护值均保持正确。
- 非法初始化及重复初始化拒绝测试通过。当前验收只覆盖固定宿主线程的整数上下文，不代表跨CPU恢复、FPU/SIMD隔离、抢占或生产多核调度已经完成。

##### Phase 5.4：真实Ring0持久任务跨CPU迁移验收通过

- 新增smp_scheduler_migration_fixture.h，使用独立16KiB持久任务栈、每CPU调度返回上下文及release/acquire所有权交接协议，实现同一个Ring0任务在多个实际QEMU vCPU之间挂起和恢复。
- 每CPU执行1000次任务工作迭代，验证实际APIC身份、CR3、中断排除、原始RSP恢复、六层调用帧、局部变量、确定性校验值、栈底保护值、唯一任务入口及终止退休。
- Running和Stopping期间禁止迁移，源CPU离开任务栈并完成停止协议后才发布目标CPU执行权。失败时保留静态任务资源，不强制回收。
- 正常BIOS Desktop/Headless 1/2/4/8 CPU完整矩阵8/8 PASS（23.6秒），累计30000次协作式挂起恢复，其中28000次跨CPU迁移。
- TLB超时兼容矩阵6/6 PASS（24.5秒），累计28000次跨CPU迁移，每组继续保守保留6个物理页。两套矩阵合计58000次挂起恢复，其中56000次跨CPU迁移，不计此前重复的最小验证场景。
- 调度元数据、返回上下文、持久整数上下文及宿主跨线程迁移四个Make测试目标全部通过（6.9秒），包含80000次宿主跨线程迁移和160000次持久上下文挂起恢复。
- 正常专项构建和超时镜像打包分别验证20及25项受保护产物不变；打包隔离54/54 PASS（17.6秒）。
- 当前正式调度仍仅允许BSP。实际跨CPU迁移属于独立SMP专项中的协作式Ring0整数上下文，不代表多核抢占、Ring3迁移、FPU/SIMD隔离或生产SMP已经实现。

##### Phase 5.4：FPU/SIMD上下文下一实施单元

优先建立512字节、16字节对齐的FXSAVE64/FXRSTOR64基础上下文，验证CPUID能力、CR0.EM/TS、CR4.OSFXSR及OSXMMEXCPT的实际状态。测试期间仅在独立SMP专项中显式启用必要硬件能力，并恢复各CPU原始控制寄存器及浮点环境。初始化必须清除所有可观察的任务浮点寄存器状态，避免前一任务数据泄漏。未完成XSAVE能力、XCR0及扩展状态大小验证之前，不开放AVX及其他扩展状态。正式Ring3的FNINIT触发#NM保护测试及-mgeneral-regs-only编译策略保持不变。

- FPU基础组件fpu_context64.h已通过宿主机3/3验收（3.8秒），覆盖CPU能力门控、CR0/CR4策略、512字节16字节对齐上下文、可信MXCSR掩码、保留位拒绝、16个XMM寄存器实际保存恢复及新上下文清零。下一步验证各实际QEMU CPU的特权控制寄存器操作及原始浮点环境恢复，再接入跨CPU任务浮点上下文切换。当前尚未开放正式Ring3浮点能力。

##### Phase 5.4：Legacy FPU/SIMD实际硬件及联合上下文验收
- 独立SMP专项完成每CPU的CR0/CR4配置、FXSAVE64/FXRSTOR64实际执行及原始硬件环境恢复。每CPU执行1000轮三种浮点环境切换，验证8个x87寄存器、16个XMM寄存器、FCW、FSW、FTW及MXCSR。
- 加强版正常QEMU矩阵8/8 PASS（23.0秒），TLB超时兼容矩阵6/6 PASS（24.3秒），累计58000轮浮点环境切换验证。正常及超时专项分别保持20及25项受保护构建产物不变。
- 新增scheduler_fpu_switch64.asm和scheduler_fpu_switch64.h，将整数栈上下文与512字节Legacy浮点上下文联合保存恢复。
- scheduler-fpu-switch64-test宿主机验收通过（3.8秒），8线程累计80000次联合上下文挂起恢复，任务与调度器的浮点状态独立保存，新任务寄存器清零、唯一入口及终止交接通过。
- 上述联合上下文验收仍限定于固定宿主线程，下一步接入真实Ring0跨CPU迁移，确保源CPU保存浮点环境并恢复自己的调度器环境之后才发布目标CPU执行权。正式Ring3浮点限制保持不变。

##### Phase 5.4：真实Ring0整数与x87/SSE联合跨CPU迁移验收通过
- 新增smp_scheduler_fpu_migration_fixture.h，保留独立纯整数迁移专项，使用独立16KiB任务栈及512字节浮点上下文验证实际联合迁移。
- 每次调度验证目标CPU支持Legacy浮点格式及可信MXCSR掩码，拒绝已启用OSXSAVE的控制状态。仅在本地中断关闭期间启用必要浮点能力。
- 实际保存恢复8个x87寄存器、16个XMM寄存器、浮点控制字、状态字、标签字及MXCSR。每次任务挂起后验证任务浮点状态、每CPU调度器浮点状态及CPU原始浮点环境，恢复CR0/CR4后才发布迁移所有权。
- 正常QEMU BIOS Desktop/Headless 1/2/4/8 CPU完整矩阵8/8 PASS（24.4秒）；TLB超时兼容矩阵6/6 PASS（25.4秒）。两套矩阵合计58000次联合上下文挂起恢复，其中56000次为实际跨CPU迁移，不计重复最小验证场景。
- 浮点基础、联合上下文切换及纯整数跨线程迁移三个宿主Make目标全部通过（5.5秒），打包隔离54/54 PASS（17.9秒），25项受保护产物保持不变。
- 当前正式调度仍仅允许BSP，正式Ring3仍禁止浮点操作。下一实施单元为独立AP Ring3执行及安全返回契约，之后验证用户态上下文迁移及抢占。不得将当前Ring0协作式迁移解释为生产多核调度完成。

##### Phase 5.4：独立AP Ring3执行及安全返回验收通过
- 新增独立AP用户态IDT、IRETQ入口、异常帧验证及每CPU私有返回上下文，完全绕开正式BSP的process_kernel_rsp及进程管理器全局running状态。
- 每个AP具有独立16KiB异常栈、私有用户地址空间、只读代码页、可写用户栈及未映射保护页。唯一DPL3软件入口为专项INT 0x80，其他异常门保持DPL0；不开放正式系统调用。
- 每个AP实际执行七项CPL3测试：正常软件中断及寄存器传递、CLI触发GP、UD2触发UD、FNINIT触发NM、内核页读取拒绝、只读代码页写入拒绝及用户栈保护页访问拒绝。
- AP返回后验证原始CR3、CR0、IDTR及TSS.RSP0恢复，解除地址空间活动成员关系；BSP确认所有工作完成后才回收每AP六个物理页。失败或未确认完成时保留资源。
- BIOS QEMU Desktop/Headless 1/2/4/8 CPU正常矩阵8/8 PASS（24.7秒），TLB超时兼容矩阵6/6 PASS（26.0秒）。两套矩阵合计44个AP执行实例、308项实际Ring3测试；单核场景仅验证无AP兼容路径。
- 两个宿主测试目标全部通过（2.3秒）；打包隔离54/54 PASS（19.0秒），25项受保护产物保持不变。
- 当前限制：仅限受控BIOS QEMU专项，用户IF保持关闭，不支持任意用户程序、不包含用户浮点上下文切换、不宣称用户数据页NX保护；正式调度仍为BSP。下一步为持久Ring3用户上下文跨AP迁移，之后推进抢占。

##### Phase 5.4：持久Ring3用户上下文跨AP迁移验收通过
- 新增位置无关用户程序、持久UserContext64捕获契约及独立用户迁移调度专项。实际验证全部15个整数寄存器、RIP、RSP、受限RFLAGS、持久用户栈及确定性校验值。
- 每次INT 0x80挂起时由当前AP捕获完整用户上下文，Running/Stopping状态禁止迁移。只有源AP退出异常栈、恢复原始CR3、CR0、IDTR、TSS.RSP0并解除地址空间活动成员关系后，才允许完成停止及发布目标CPU所有权。
- BIOS QEMU Desktop/Headless 1/2/4/8 CPU正常矩阵8/8 PASS（25.9秒），TLB超时矩阵6/6 PASS（27.6秒）。两套矩阵合计44000次用户态挂起恢复，其中40000次实际跨AP迁移，另有12次终止返回。单AP场景验证同核恢复，单CPU场景仅验证无AP兼容路径。
- 四个宿主测试目标全部通过（5.9秒），SMP调度元数据测试10/10；打包隔离54/54 PASS（17.5秒），25项受保护产物保持不变。
- 当前仍为协作式整数Ring3迁移，用户IF关闭。下一步为独立AP LAPIC定时器异步抢占，不能将INT 0x80主动挂起视为抢占。正式BSP调度策略保持不变。

##### Phase 5.4：真实Ring3硬件定时器抢占及跨AP迁移验收通过
- 新增独立AP一次性LAPIC定时器、E2硬件中断入口、IF开启的IRETQ及持久用户上下文捕获契约。抢占IDT全部256个门均为DPL0，不提供任何用户态主动让出入口。
- 使用完全不含INT、SYSCALL或主动调度操作的用户态循环，验证真实定时器异步抢占、全部15个整数寄存器、RIP、RSP、受限RFLAGS、持续执行进度及用户栈完整性。
- 每次抢占要求真实LAPIC ISR证据，停止并屏蔽定时器、执行EOI并验证ISR/IRR清空。源CPU恢复CR3、CR0、IDTR及TSS.RSP0后才解除活动成员关系和调度所有权。
- BIOS QEMU Desktop/Headless 1/2/4/8 CPU正常矩阵8/8 PASS（34.7秒）；TLB超时矩阵6/6 PASS（37.9秒）。合计1408次实际硬件定时器抢占，其中1272次跨AP迁移，12次任务终止。单CPU场景仅验证无AP兼容路径。
- 十个宿主测试目标全部通过（10.5秒），打包隔离54/54 PASS（19.4秒），25项受保护构建产物保持不变。
- 当前定时器采用专项固定初始计数62500、16分频，不代表已校准的正式调度时间片。恢复的是受控AP接收环境建立后的定时器基线，不宣称恢复全部固件APIC初始状态。
- 当前正式Manager仍为BSP独占。下一实施单元为用户态Legacy x87/SSE与异步抢占联合迁移，随后推进正式共享资源同步及调度集成。原生容器Phase 6继续排除在当前实施计划之外。

##### Phase 5.4：Ring3整数与Legacy浮点联合硬件抢占验收通过
- 实际CPL3非协作式PXOR负载通过LAPIC异步抢占及跨AP迁移测试。根据中断RIP和整数迭代次数验证XMM0计算结果，同时验证其余15个XMM寄存器、8个x87寄存器及FCW/FSW/FTW/MXCSR持久状态。
- 每次调度恢复任务浮点环境，每次抢占保存用户状态并恢复源CPU原始浮点环境及CR0/CR4，之后才允许调度所有权移交。
- 正常BIOS QEMU矩阵8/8 PASS（35.0秒），TLB超时矩阵6/6 PASS（46.3秒）。联合浮点专项累计1408次硬件抢占，其中1272次跨AP迁移。单CPU场景不包含AP执行。
- 十一个宿主测试目标全部通过（10.1秒），打包隔离54/54 PASS（17.1秒），25项受保护构建产物保持不变。
- 当前仅验证受控Legacy浮点上下文及实际SSE运算，不宣称AVX/XSAVE或任意用户程序已支持多核执行。正式Manager仍为BSP独占。

##### Phase 5.4：正式共享资源并发化实施计划
- PMM的两位页状态位图、分配搜索提示和统计必须采用统一互斥边界。首先同步真实生产分配器，再验证实际多CPU并发分配释放，而非仅测试模拟分配器。
- Heap块链表、拆分、合并、释放验证及统计使用独立锁。初始化需要避免持有Heap锁时调用低秩PMM锁；初始化仍限定为BSP启动阶段。
- 保持AddressSpace(30) -> PhysicalMemory(40) -> KernelHeap(50)锁顺序。不得持有这些锁等待IPI、执行阻塞操作或调度切换。
- VMM注册表互斥本身不足以保护远程正在使用的页表。后续必须分别处理地址空间生命周期、活动CPU登记、失效确认、页面退休和共享设备映射发布，不能仅添加全局锁即宣布VMM支持SMP。

##### Phase 5.4：正式PMM与KernelHeap并发操作验收通过

- 正式物理页分配器使用独立IRQ自旋锁保护压缩页状态表、连续页搜索、分配、完整释放及统计快照。正式KernelHeap使用独立IRQ自旋锁保护块链表、拆分、合并、释放及统计；初始化仍限定为启动阶段，通过release/acquire发布完整元数据，不在Heap锁内调用PMM。
- AMD64保留32/64位原子类型的lock-free编译期保证；i386仅实例化原生32位原子别名。两个i386分配器目标文件均以-Wall -Wextra -Werror成功编译，nm未发现libatomic或__atomic运行时依赖。
- 独立SMP专项负载直接调用正式分配器，每CPU执行1000轮，每轮4组物理页与堆内存分配释放；验证连续页对齐、存活地址范围互斥、数据完整性、非法释放拒绝、IRQ状态恢复和最终统计基线恢复。
- SeaBIOS QEMU Desktop/Headless正常矩阵1/2/4/8 CPU全部通过（8/8，47.7秒），累计120000组分配释放。独立TLB缺失投递故障注入矩阵2/4/8 CPU全部通过（6/6，45.2秒），累计112000组分配释放，所有超时场景继续保留6个不确定生命周期的物理页，BSP维持可调度状态。
- 独立构建隔离验证通过（30.7秒），正常专项构建和隔离测试保护20个既有产物，故障注入镜像构建保护25个既有产物，哈希均未改变。首次超时测试使用旧专项ISO导致新增日志缺失，重新构建后通过，未放宽任何验收断言。
- 当前结论仅覆盖已验证的分配器并发操作，不代表任意共享对象生命周期、并发初始化、IRQ延迟上界或正式多核进程调度已经完成。正式Manager仍由BSP独占。下一实施单元为VMM元数据同步、地址空间活动CPU跟踪与安全回收契约。

##### Phase 5.4：正式VMM元数据及独占硬件所有权验收通过

- AMD64 VMM使用AddressSpace IRQ自旋锁保护地址空间注册表、软件页表遍历、映射与解除映射、私有页表回收及设备映射元数据。初始化采用release/acquire发布；内部translate_locked避免递归获取非递归锁。保持AddressSpace(30) -> PhysicalMemory(40)锁顺序。
- 每个私有地址空间建立生命周期绑定的硬件所有权记录，普通activate路径只允许一个完整APIC ID持有者。CR3切换前登记新所有者，切换完成后注销旧所有者。非所有者不得编辑或销毁活动地址空间；销毁失败时保留不可重新激活的退休记录。
- 共享TLB专项通过独立注册表保留状态与普通VMM操作隔离。只有完整失效确认、全部CPU离开及专项活动状态退休后才允许解除保留。故障注入时明确验证activate、map、unmap和destroy均被拒绝，继续保留全部6个物理页。
- 宿主所有权状态机及32轮八线程竞争测试通过。真实QEMU负载每CPU完成128轮私有地址空间生命周期，每轮建立三个不同页表分支的映射，检查真实CR3切换、相同虚拟地址隔离、映射权限、活动退休拒绝、空页表回收及最终PMM统计恢复。
- 最新SeaBIOS QEMU Desktop/Headless正常矩阵8/8通过（44.7秒），故障注入矩阵6/6通过（45.5秒）。合计7424轮私有地址空间生命周期、22272次私有映射，以及14次共享竞争测试。每次竞争只有一个硬件执行所有者，所有其他CPU各自验证四类远程操作拒绝，合计176次明确拒绝；全部离开后验证重新激活及资源回收。
- 正常及超时专项镜像构建分别保护20和25个既有产物，哈希未改变。正式Manager仍为BSP独占。当前VMM支持已验证的独占执行与跨CPU所有权交接，不代表任意共享用户地址空间的生产级shootdown已完成。普通translate返回快照而非数据页生命周期引用；后续仍需处理用户复制期间的映射稳定性、进程对象所有权、正式调度器及共享设备映射发布。

##### Phase 5.4：正式AMD64用户内存复制事务验收通过

- UserMemory在AMD64上统一调用VMM有界复制事务，使用同一AddressSpace IRQ自旋锁覆盖完整范围验证及实际复制，消除验证与逐页转换之间的页表生命周期竞态。保留65536字节上限、完整验证后才复制、空指针和零长度拒绝等原有语义。
- 远程硬件所有者及共享生命周期保留状态禁止普通用户复制。调用者仍负责AddressSpace对象和内核缓冲区生命周期；映射中的数据页不得绕过VMM直接释放。i386保留原路径，严格编译语法检查通过。
- 每CPU执行128轮，每轮分别验证本地活动与非活动地址空间的跨页复制、缺页拒绝、只读尾页无部分写入、物理内容一致性和IRQ恢复。最新正常矩阵8/8通过（42.2秒），TLB超时矩阵6/6通过（42.2秒），累计14848组复制验证及88次远程所有权复制拒绝。专项镜像构建继续保护20/25个既有产物。
- 下一实施单元为正式Manager执行契约重构：先解除AMD64全局process_kernel_rsp依赖，在保持正式BSP行为不变的情况下建立CPU归属明确、一次性消费的返回栈记录；随后接入正式任务生命周期与调度票据。VFS、GUI、网络、TTY和服务管理仍不得未经同步直接在AP执行。

##### Phase 5.4：正式AMD64进程返回栈CPU归属改造验收通过

- 移除interrupt_entry64.asm中的全局process_kernel_rsp，改用永久CPU归属返回记录。正式汇编通过process_arm_return64登记悬挂的SysV调用者栈，通过process_consume_return64验证CPU身份、当前CR3、IRQ状态、完整中断帧范围及返回栈边界后一次性消费记录。
- 返回调度栈后必须完成finish验证，随后才能恢复CR0、内核CR3及TSS RSP0。无效或不完整返回记录直接停止当前CPU，不使用未经验证的栈指针，也不发布可迁移状态。
- 宿主生命周期测试和八线程80000次独立返回事务全部通过。实际内核符号检查确认旧process_kernel_rsp不存在，四个正式入口及桥接符号正常链接。
- SeaBIOS QEMU正常矩阵8/8通过（40.6秒），TLB超时矩阵6/6通过（41.8秒）。故障注入构建保护25个既有产物，正式BSP进程执行及后台回收正常。
- 当前只发布BSP返回记录，不因此授权AP进入正式Manager。下一步将现有Smp::Scheduler接入正式进程生命周期，先完成BSP单CPU队列、调度票据、Stopping屏障、等待代次及资源退休的一致性验证，再扩展实际AP调度。

##### Phase 5.4：正式Manager调度队列接入验收通过

- 正式AMD64 Manager不再使用全局cursor扫描Ready进程，改用Smp::Scheduler FIFO队列与生命周期代次句柄。创建完成后才发布Ready任务，硬件激活失败通过cancel_claim保持原队列顺序，旧调度票据不可重复使用。
- 任务停止时先进入Stopping，保存上下文并返回调度栈，恢复内核CR3及TSS RSP0之后才完成停止事务。GUI、网络、TTY和ShellWorker现有阻塞路径统一使用WaitTicket唤醒；资源完全回收后才允许退休调度元数据。
- 宿主调度器测试11/11通过，包括新增硬件激活取消契约、150000次独立并发派发、80000次并发平衡派发、1000轮竞争唤醒和1000轮唤醒/终止竞争。
- 正式Manager启动自检覆盖16个真实进程容量、32次CPL3派发、FIFO顺序、公开进程状态与调度状态一致性、终止未回收容量限制、过期句柄拒绝、槽位复用及PMM基线恢复。
- 最新SeaBIOS QEMU正常矩阵8/8通过（43.5秒），TLB超时矩阵6/6通过（45.9秒）。新增正式调度器标记、TTY阻塞生命周期及文件视图隔离均成为强制验收条件。故障注入构建保护25个既有产物。
- 当前正式Manager仅授权BSP调度。下一步建立CPU归属执行记录并对未授权CPU实施明确入口拒绝；随后开展无SMP宏的正式配置BIOS/UEFI回归，以及受限AP正式派发路径。不得直接开放尚未同步的服务接口。

### Phase 5.4：正式进程管理器 CPU 归属边界与独立运行回归

- 正式 Manager 使用按 CPU 归属验证的执行记录，当前仅授权 BSP，未授权 AP 不得访问进程管理、派发及生命周期修改入口。
- 真实 AP 授权边界与 SMP 同步联合验收通过：Desktop/Headless × 1/2/4/8 CPU，BIOS 8/8。
- TLB 确认缺失故障注入联合验收通过：Desktop/Headless × 2/4/8 CPU，BIOS 6/6。每个场景保留 6 个相关物理页，BSP 后台调度继续正常运行。
- 新增 build_scheduler_regression_images.py 与 test_runtime_qemu.py --scheduler-regression --runtime-probe，独立构建关闭 SMP/AP 专项宏的正式配置镜像，98 项受保护产物哈希保持不变。
- 正式配置运行回归通过 12/12：SeaBIOS、AMD64 UEFI、IA32 UEFI 各 4 项，覆盖 Desktop/Headless 与有网络/无网络组合。IA32 UEFI 验收使用 AMD64 内核，不代表 i386 内核运行验收。
- 全部正式配置日志均包含生产 FIFO 容量、代际、退役自检及后台执行和回收通过标记，RUNNING CPUS=1。
- 当前仍未开放正式 AP 进程派发。下一实施单元为受限 AP 用户态执行与正式 Manager 生命周期契约接入，继续禁止未经同步的共享服务访问。上述结果不代表通用生产 SMP 或真实硬件验收完成。

### Phase 5.4：正式进程对象受限 AP 协作派发

- Scheduler 新增空闲 CPU 授权集合切换和首次派发之前的亲和性配置。授权切换要求全部任务槽为空，保留任务代际，拒绝运行中、停止中及尚未退役任务存在时切换授权。宿主机验收 12/12。
- 新增 SMP 专项独立 RestrictedDispatch64 执行路径，直接使用正式 Manager 创建的真实进程 Slot、PID、地址空间、用户页、内核栈及正式 Scheduler，而非独立模拟任务。
- 每个 AP 执行 32 次真实 CPL3 主动让出，跨 AP 恢复持久整数上下文。当前 2/4/8 CPU 场景分别验证 32/96/224 次让出和 34/98/226 次派发，额外两次派发对应禁止服务调用与最终退出。
- 真实用户程序验证禁止 WriteLog 调用返回 PermissionDenied，校验 R12 累积值及最终退出状态。AP 陷阱处理不调用共享 TTY、VFS、GUI、网络、日志或全局时钟服务。
- 停止提交前验证私有返回栈、CR3、CR0、TSS RSP0、IDT 与执行 CPU 归属，拒绝 Stopping 状态迁移及重复停止提交。全部 AP 完成后由 BSP 通过正式 Manager 回收资源并恢复仅 BSP 的 Scheduler 授权。
- 物理页回收采用该进程实际分配增量与回收前后统计差，避免 AP 启动永久资源和其他专项预分配造成跨阶段基线误判。
- 未授权 CPU 调用 Manager::self_test 直接拒绝，不再产生共享诊断输出；原有未授权入口负向测试保留。
- 最新 BIOS SMP 联合验收 8/8，耗时 33.6 秒；TLB 确认缺失故障注入联合验收 6/6，耗时 35.4 秒。二者均强制验证新增 Manager AP 专项日志、原有验收顺序和禁止错误标记。
- 正式配置独立构建成功，RestrictedDispatch64、AP 用户执行入口及专项标记均未进入正式内核；98 项受保护产物哈希未变化。
- 本单元仅证明受控真实进程协作派发、迁移和回收，不代表正式环境已经开放 AP 调度。当前普通 Manager 入口、正式运行 CPU 数量仍保持 BSP only。下一单元为正式进程对象的 AP 硬件定时器抢占、安全停机和受限异常处理。

- 受限 AP 协作派发接入后的最新正式配置运行回归全部通过 12/12：SeaBIOS 4/4（36.9 秒），AMD64 UEFI 4/4（50.3 秒），IA32 UEFI 引导 AMD64 内核 4/4（48.3 秒）。未开放正式 AP 调度，原有后台进程运行与回收正常。

### Phase 5.4：正式进程对象硬件定时器抢占验收通过

- 新增非主动让出的正式 Manager 测试进程，复用实际 PID、Slot、Scheduler、VMM 地址空间和内核返回栈。与此前协作任务依次执行，分别使用独立的协作 IDT 和硬件抢占 IDT。
- 每个 AP 完成 32 次真实 LAPIC one-shot 定时器抢占。2/4/8 CPU 场景分别完成 32/96/224 次，正常与 TLB 故障注入矩阵累计验证 1408 次正式进程硬件抢占。
- 验证 RIP 指令边界、整数寄存器、用户栈、IF、单调计算进度及持久上下文迁移。宿主机上下文策略测试通过 4 项合法捕获和 10 项非法输入拒绝。
- 实际硬件 ISR 证据确认后才允许 EOI；每次抢占恢复原 CR3、CR0、IDT、TSS RSP0 和调度器栈后提交停止状态。全部 AP 释放私有定时器后才允许 BSP 验收和回收两个正式进程。
- 协作阶段切换到抢占阶段时先撤销旧执行轮次归属，再发布新阶段和 CPU 1 执行权限。
- 最新 BIOS SMP 联合验收 8/8（52.4 秒）；TLB 确认缺失故障注入联合验收 6/6（34.3 秒）。专项构建分别保护 20 项、25 项现有产物哈希不变。全部场景保留 BSP 后台进程运行能力，故障注入仍保留 6 个相关物理页。
- 当前硬件抢占和预算终止仅在明确授权的独立专项镜像内实施，用户浮点仍受限，未开放普通 AP Manager 接口、任意用户程序 AP 调度或正式多核在线状态。

##### Phase 5.4：真实Process Slot的Legacy浮点抢占与跨AP迁移

- 新增process_fpu64.h，每个正式进程持有独立512字节、16字节对齐的Legacy浮点镜像，在首次调度发布前初始化，槽位回收时清除。普通Ring3仍保持原CR0.TS限制。
- 新增CPU局部浮点会话，验证CPUID、OSXSAVE关闭状态及可信MXCSR掩码，执行FXSAVE64/FXRSTOR64，并在调度所有权移交前验证源CPU原始浮点环境和CR0/CR4恢复。
- 受限AP正式进程抢占载荷新增PXOR xmm0,xmm15，覆盖INC、PXOR、MOV及循环跳转四个异步指令边界。每次实际定时器抢占验证整数寄存器、8个x87槽、16个XMM寄存器、控制字、状态字及MXCSR，并要求实际SSE运算取得进展。
- 宿主基础组件4/4 PASS；受限程序5个合法捕获及12个非法捕获全部PASS。正常BIOS QEMU Desktop/Headless 1/2/4/8 CPU矩阵8/8 PASS（34.8秒）；TLB确认超时Desktop/Headless 2/4/8 CPU矩阵6/6 PASS（34.0秒）。两组矩阵累计1408次正式进程Legacy浮点硬件抢占，其中1272次跨AP迁移。
- TLB确认缺失时继续拒绝地址空间退休并保留6个物理页，最终恢复BSP独占调度。正常及故障专项打包分别验证20及25项受保护构建产物不变；非SMP正式配置独立混合ISO构建成功，98项受保护产物不变。
- 当前验收仍限定于显式授权的独立BIOS QEMU SMP专项，不代表任意应用、多进程并发浮点执行、AVX/XSAVE、真实硬件或正式AP在线调度已经开放。下一步推进普通进程Legacy浮点授权与隔离验收，以及通用多核调度和共享服务访问边界。

- 上述正式进程Legacy浮点集成补充回归完成：六组宿主Make测试目标全部通过（7.6秒），SMP调度器12/12 PASS；非SMP正式配置BIOS Desktop/Headless、network/nonet矩阵4/4 PASS（42.8秒）。这些结果不包含本轮UEFI回归。

##### Phase 5.4：正式BSP进程Legacy浮点授权与生命周期验收

- 新增Manager::authorize_legacy_fpu可信内核启动授权接口。默认拒绝，仅允许首次派发之前授权，不提供用户态授权系统调用；拒绝无效PID、重复授权、已派发任务及未授权AP调用。
- 正式BSP派发路径接入CpuSession，在进入用户态前恢复独立浮点镜像，退出用户态后保存进程状态并恢复原始CPU浮点环境及CR0/CR4，之后才允许完成调度所有权移交。
- 真实Ring3双进程交替执行x87/SSE指令，验证协作让出后的寄存器隔离及不同退出值；非协作SSE循环连续三次硬件抢占并取得进展，非法指令异常、终止回收、槽位复用清零及迟到授权拒绝均纳入启动自检。
- 宿主浮点组件5/5 PASS，SMP及非SMP进程对象编译成功。正式配置BIOS、UEFI x64、UEFI IA32各四组Desktop/Headless、network/nonet矩阵累计12/12 PASS（147.5秒），强制验证PROC-FPU唯一成功标记及执行顺序。
- 最新SMP正常BIOS矩阵8/8 PASS（35.9秒），包含未授权AP拒绝、受限AP浮点抢占迁移及BSP浮点生命周期自检。正式配置及SMP独立构建分别验证98及20项受保护产物不变。
- 当前普通应用仍默认integer-only，SDK编译策略不变；可信内核可以显式授权Legacy浮点进程。尚未开放任意ELF应用AP执行、通用并发进程管理、AVX/XSAVE及正式AP在线调度。后续重点转入执行权限拆分与共享状态并发保护。

- 最新Legacy浮点授权实现的TLB超时兼容矩阵6/6 PASS（34.5秒），专项打包12.5秒，25项受保护构建产物保持不变。至此本实施单元的宿主、正式配置及SMP正常/故障回归全部通过。

##### Phase 5.4：通用多核执行权限与共享资源边界

- 将CPU身份记录、进程执行授权和BSP管理权限明确分离。CPU资源准备完成不等于获得执行权限，获得执行权限也不等于获得共享服务管理权限。
- 首先建立独立执行授权组件及并发验收，保留现有BSP独占Manager行为。随后接入实际进程派发路径，确保启动发布、停止确认和撤销授权之间不存在资源回收竞态。
- 不得在持有共享自旋锁时进入Ring3、等待其他CPU或执行可能阻塞的设备操作。无法确认CPU离开任务栈、地址空间及浮点环境时，必须保留相关资源。

- 已新增smp_execution_authority.h独立执行授权组件，宿主验收3/3 PASS（4.2秒），覆盖默认BSP独占、显式AP授权、代际租约、双阶段撤销及不确定CPU保留策略。8个宿主线程累计80000次独立执行租约生命周期通过。当前仅证明授权状态机的软件契约，尚未证明真实AP通用并发进程执行。

- 正式BSP派发路径已接入代际执行租约，覆盖无任务、FPU进入失败、地址空间激活失败及正常停止分支。正常退出在恢复内核地址空间、CPU浮点环境和清除CPU本地任务引用后释放租约。管理权限查询期间关闭本地中断，避免自旋锁中断重入死锁。
- 最新正式配置独立构建成功（178.0秒），98项受保护产物不变；BIOS、UEFI x64、UEFI IA32运行时矩阵12/12 PASS（137.7秒）。SMP独立构建成功（24.6秒），20项受保护产物不变；正常BIOS SMP矩阵8/8 PASS（35.2秒）。当前正式可调度CPU数量仍为1，AP通用执行尚未开放。

- BSP执行租约接入后的TLB超时独立构建成功（13.1秒），25项受保护产物不变；故障矩阵6/6 PASS（46.9秒），每组均保留6页且正式可调度CPU数量仍为1。
- 后续AP执行授权必须区分启动前资源准备、硬件就绪确认、执行授权发布、代际租约占用、停止确认和撤销。RestrictedDispatch64现有prepare发生在AP实际执行之前，不得仅凭CPU发现数量或IDT准备成功直接授予执行权限。AP失败路径继续保留租约及相关资源，禁止未经确认的回收。

- 执行授权组件已支持分阶段资源登记及有效租约查询，新增宿主验收通过，累计4/4 PASS（5.2秒），包含80000次并发生命周期；正式进程对象编译通过。资源登记不隐式授权，撤销期间禁止新租约，但允许已有执行者完成安全退出。

- 受限AP实际Ring3执行已纳入正式执行授权组件：启动前登记资源，全部目标CPU到达WorkGate后由BSP发布执行授权，每次派发取得代际租约，中断返回验证租约有效性，恢复CR3、CR0/CR4、IDT、TSS及任务返回栈后释放租约。全部Worker完成后执行双阶段撤销，进程回收前必须恢复BSP独占授权状态。
- 最新SMP独立构建22.3秒，20项受保护产物不变；Desktop/Headless各1、2、4、8 CPU正常矩阵8/8 PASS（35.9秒）。目前受限AP任务仍采用串行所有权交接，不代表普通应用已经能够并发运行于多个CPU。

- AP执行授权撤销后的拒绝重新派发断言及BSP空队列租约释放断言已通过。最新SMP正常矩阵8/8 PASS（48.2秒），TLB超时矩阵6/6 PASS（36.5秒），分别保持20及25项受保护构建产物不变。执行授权实施单元完成，后续进入进程对象并发所有权及停止发布协议。

##### Phase 5.4：进程元数据并发保护与停止发布

- 当前生产路径在complete_stop之后才写入Slot.scheduler_wait并清除CPU本地running/ticket；wake_blocked在scheduler.wake之后才提交返回寄存器及Ready状态。上述顺序在BSP独占条件下可用，但不能直接扩展到并发AP派发。
- 首先建立调度器状态与进程元数据的原子提交边界：完成所有可失败的前置验证，再提交有界、不可阻塞的内存状态，最后发布调度器可见状态。失败不得执行提交操作；提交期间不得递归进入调度器、调用共享服务、分配页面或等待其他CPU。
- Ready发布必须发生在寄存器、FPU、CR3、任务栈及CPU本地引用安全处理之后；Blocked发布必须同时提交有效等待票据；唤醒发布必须晚于返回寄存器写入和等待票据失效；Terminal发布必须保证远端任务不再持有可访问的资源引用。
- 后续另行建立管理侧进程对象生命周期保护。仅调整调度发布顺序不能替代Slot并发所有权及回收协议，也不能直接开放普通应用AP执行权限。

- 已实现Scheduler::complete_stop_commit及wake_commit原子提交接口，保留旧接口兼容性。正式BSP停止路径在调度状态发布之前提交等待票据并清除CPU本地任务引用；唤醒路径在Ready发布之前写入返回寄存器、清除等待票据及更新进程状态。
- 宿主调度器13/13 PASS，新增跨线程元数据发布测试通过，原有80000次并发派发、1000次阻塞事件及1000次唤醒/终止竞争测试通过。执行授权组件4/4 PASS。正式freestanding进程对象编译通过（4.3秒）。下一步进行真实内核回归及进程对象生命周期保护。

- 原子停止及唤醒提交机制完整回归通过：正式配置12/12 PASS（140.7秒），SMP正常矩阵8/8 PASS（52.6秒），TLB超时矩阵6/6 PASS（57.6秒）。三类独立构建分别保持98、20、25项受保护产物不变。停止及唤醒发布实施单元完成。正式调度仍保持BSP独占，不能将上述回归视为普通应用多核并发执行已经完成。

- 新增smp_process_lifetime.h独立进程生命周期组件。生命周期元数据与Slot载荷分离，支持Empty、Constructing、Live、Retiring及Quarantined状态，管理、执行和回收采用互斥代际租约。宿主验收3/3 PASS（5.5秒），包括80000次并发独占访问、过期租约拒绝及失败构造回收隔离。当前尚未接入实际进程对象。

- 进程生命周期组件已接入实际平坦程序与ELF构造、初始发布、资源回收、BSP派发及受限AP派发。永久代际元数据独立于Slot清零操作，执行期间持有载荷租约，硬件恢复后释放。正式进程对象编译通过，最新SMP正常矩阵8/8 PASS（52.5秒），20项受保护产物不变。管理侧访问保护及通用并发派发仍待完成。

- 管理侧已接入RAII载荷租约，覆盖进程查询、终止、启动能力配置、Legacy浮点授权及GUI/TTY/网络/ShellWorker等待处理；网络资源清理已移入独占回收区间，隔离槽位不再参与构造选择。
- 新增Scheduler::claim_if联合派发接口，在Ready任务出队及Running发布前获取进程执行载荷租约。BSP停止提交时在最终载荷访问及CPU本地引用清理后释放载荷租约。既有宿主调度器13/13、生命周期3/3及正式进程对象编译通过（6.2秒）。新增联合所有权专项测试及完整QEMU回归尚待最终验收。
- 当前Slot注册表仍依赖BSP串行管理与受限AP专项门控。一般并发注册表查询、构造及退休需要独立发布协议；当前不得直接解除AP串行门控或开放任意ELF应用并发执行。

- 联合所有权宿主专项验收通过，生命周期测试累计4/4 PASS（4.1秒）。管理租约竞争时保持Ready队列、FIFO位置和派发代际不变；释放管理租约后可以正常取得执行租约，跨CPU迁移后旧租约失效，Terminal状态及载荷引用清空后才允许独占回收。

- 进程生命周期及联合派发实施单元完整回归通过：正式配置12/12 PASS（155.3秒），SMP正常矩阵8/8 PASS（54.5秒），TLB超时矩阵6/6 PASS（55.9秒）；98、20及25项受保护构建产物分别保持不变。

##### Phase 5.4：进程注册表并发发布与代际索引

- 建立独立于Slot可变载荷的固定容量进程注册表，以PID、TaskHandle及生命周期代际共同标识进程。注册表查找与载荷租约获取必须在同一受保护边界内完成，禁止先返回裸指针再尝试取得所有权。
- 锁顺序固定为Scheduler -> Registry -> Lifetime。任何管理路径不得持有Registry或Lifetime内部锁进入Scheduler；任何锁均不得跨越Ring3执行、设备操作、资源分配或IPI等待。
- 构造期间禁止外部查找，完整初始化之后发布索引；回收前必须取得独占回收租约并撤销外部索引。失败回收保留隔离代际及必要资源，不允许重新分配该槽位。

- 独立进程注册表宿主验收2/2 PASS（5.9秒），覆盖索引发布、重复标识拒绝、代际租约获取、撤销、槽位复用、失败隔离及80000次并发索引访问。下一步接入真实进程创建、派发和回收路径。

- 正式AMD64 Manager已完成进程注册表接入。PID及Slot索引统一通过注册表取得管理租约，派发通过代际TaskHandle取得执行租约。移除生产路径裸Slot查询；专项裸指针查询必须满足BSP独占授权和全局执行静止条件。
- Slot构造前先取得永久生命周期记录的独占构造所有权，再初始化可变载荷。PID单调分配，不允许回绕复用；构造失败执行保守回滚。回收必须先撤销注册表索引并取得独占回收租约，失败时保留隔离状态。
- AP停止提交使用complete_stop_commit，在真实硬件上下文恢复后清除CPU本地引用、提交WaitTicket及释放载荷租约，最后发布Ready或Terminal。提交后禁止访问已释放所有权的可变进程载荷。
- 注册表宿主测试累计3/3、生命周期测试4/4通过，包含80000次并发操作专项。正式配置、最小化进程对象及SMP专项对象编译通过。
- 新增真实AP执行所有权与BSP注册表管理重叠验收。AP1实际进入Ring3并触发受限系统调用，在验证执行租约、活动CR3及真实陷入上下文后发布有界握手。BSP在AP继续持有执行及载荷租约期间完成32轮独立进程创建、发布、查询、终止、回收与代际复用。
- 每轮验证AP进程管理查询、终止及回收均被拒绝；独立进程正常发布及退休；旧PID、旧TaskHandle失效；槽位安全复用且代际严格递增；AP调度状态持续为Running。完成全部操作后才允许AP继续执行。单CPU明确跳过此专项。
- 最新BIOS SMP正常矩阵8/8通过（39.4秒），TLB确认超时矩阵6/6通过（34.7秒）。两个矩阵累计384轮真实AP所有权重叠的BSP进程生命周期操作。所有6组超时场景均保留6个物理页，正常与超时专项构建分别保护20、25项既有产物，哈希不变。此前正式配置BIOS、UEFI x64及UEFI IA32回归12/12通过；新增实验代码后正式及最小化对象重新编译通过。
- 本单元验收完成。当前真实AP之间仍采用串行执行门控，BSP与AP管理操作重叠不等于多个用户任务在不同AP上同时运行。正式Manager仍为BSP独占，任意共享服务系统调用尚未授权。下一单元首先实现独立多任务并发AP专项，随后解决共享系统调用执行边界。

##### Phase 5.4：真实多任务并发AP执行及共享系统调用隔离（实施中）

- 保留既有串行协作迁移、硬件抢占、Legacy浮点迁移及BSP注册表并发管理验收，不以解除全局串行门控的方式直接开放并发。
- 新增独立多任务执行子阶段：BSP预先构造独立真实进程，为每个AP配置固定CPU亲和性；在既有串行专项结束后，各AP使用私有派发票据、执行租约、载荷租约、CR3、TSS及返回栈独立执行。
- 利用真实CPL3陷入后的有界原子屏障，验证不同AP同时持有不同Running任务，并在同一虚拟地址上验证独立进程数据及寄存器状态。至少完成多轮同步让出和最终退出；单AP场景不得宣称已验证AP之间并发。
- 每次停止必须先完成硬件恢复及CPU本地引用清理，再释放载荷并发布调度状态；失败不得推断硬件已经离开，不得回收不确定资源。最终仅由BSP在全部AP完成且授权撤销后统一回收，核对真实物理页分配差值及注册表清空。
- 共享TTY、VFS、GUI、网络、ShellWorker及设备管理系统调用继续拒绝。后续单独建立受限共享服务请求提交及完成协议，不在本实验阶段直接开放任意ELF应用并发执行。

- 真实多任务并发AP执行子阶段验收通过。新增每CPU独立ConcurrentCpu记录，持有代际派发票据、执行载荷租约及真实Process Slot。保留此前串行迁移、抢占及Legacy浮点测试，待串行任务全部停止后发布独立AP调度队列。
- 每个AP执行独立真实Ring3进程，使用相同用户虚拟栈地址保存不同CPU令牌，通过32次让出及1次退出验证私有栈数据、整数寄存器上下文以及33轮真实陷入屏障。所有参与AP到达同轮陷入屏障之前禁止发布Stopping，证明多个不同进程的硬件执行所有权确实重叠。
- 每轮独立恢复CR3、CR0、CR4、IDT、TSS RSP0和调度返回栈，在停止提交内清除CPU本地载荷引用并释放租约，最后发布Ready或Terminal。全部AP确认离开并撤销执行授权后，BSP统一回收，验证旧PID及调度句柄失效、注册表清空和PMM页数恢复。
- 最新正常BIOS SMP矩阵8/8通过（33.7秒），TLB超时矩阵6/6通过（34.4秒）。两个完整矩阵累计验证44个独立并发专项进程、1452次真实Ring3派发及396轮陷入屏障，其中264轮为多个AP执行所有权重叠屏障。单CPU跳过专项，单AP不宣称多AP并发；8 CPU配置验证七个独立AP进程同时持有执行所有权。
- 最新正式配置重新构建成功，BIOS、UEFI x64及UEFI IA32运行回归12/12通过，正常SMP、TLB超时及正式回归构建分别保护20、25、98项产物，哈希不变。全部6组TLB确认缺失场景仍保留6个物理页。
- 当前结论仅覆盖隔离BIOS QEMU专项中的固定亲和性整数任务并发，不代表任意应用、并发浮点任务、共享服务或真实硬件生产SMP已经开放。下一子阶段为共享系统调用的代际请求、BSP代理执行与阻塞唤醒协议。

##### Phase 5.4：共享服务请求与BSP代理执行（实施中）

- 新增固定容量ServiceRequests状态机，使用TaskHandle代际、请求sequence、DispatchTicket及WaitTicket绑定真实进程和阻塞周期。请求只允许携带有界内核副本，不保存用户指针或进程载荷引用。
- 状态转换为Empty -> Reserved -> Pending -> Serving -> Completed -> Empty。AP仅可预留及发布自身请求；BSP独占服务领取、完成、取消和退休操作。未完成硬件离开确认的请求不可发布，Serving请求禁止重复执行或不确定取消。
- 宿主专项3/3通过（5.5秒），覆盖有界复制、错误CPU拒绝、重复请求、部分写入、过期代际、取消、槽位复用及七个AP生产者与单BSP消费者之间70000次并发请求。
- 下一步接入真实AP进程阻塞及BSP日志代理。先验证单一明确允许的服务操作，其他共享服务保持拒绝，不开放任意系统调用。

##### Phase 5.4：共享服务代理及多核调度专项最终验收

- 真实AP进程通过INT 0x80提交LogWrite请求。AP负责校验用户地址及复制有界数据，在停止提交中登记WaitTicket并释放载荷所有权，恢复CR3、CR0、CR4、IDT、TSS及返回栈并释放执行租约后，才允许向BSP发布Pending请求。
- BSP独占领取并执行实际Logging::write_user，验证PID、TaskHandle、DispatchTicket、WaitTicket、Blocked状态及硬件离开证据。实际写入结果通过wake_commit提交；管理租约释放后才通知AP重新派发。禁止AP直接操作共享日志服务及其他未授权共享服务。
- Reserved、Pending、Serving及Completed请求保留任务代际，未解决请求禁止进程终止和资源回收。新增Serving期间真实Manager终止及回收拒绝验收。失败状态不得推断为已完成，不允许重复执行已有副作用的服务。
- ServiceRequests宿主验收4/4通过，包含70000次并发请求、部分写入、过期请求拒绝、取消及服务完成后唤醒失败的隔离测试。联合调度器13/13、注册表3/3、进程生命周期4/4、CPU执行授权4/4，累计28项宿主专项通过。
- 真实并发专项扩展为每AP 32次LogWrite、32次Yield及1次Exit，共65轮陷入屏障。各AP使用独立可打印日志令牌，QEMU脚本独立验证参与CPU恰好输出32次、未参与CPU零输出，禁止以内核PASS标记替代真实服务副作用验证。
- 最终源码正常BIOS SMP矩阵8/8通过（45.6秒），TLB超时矩阵6/6通过（46.9秒）。两组矩阵累计1408次真实BSP日志代理、5632字节实际日志输出、2860次真实独立进程Ring3派发及780轮陷入屏障，其中520轮验证多个AP执行所有权重叠。全部6组TLB确认缺失场景仍保留6个物理页。
- 最新正式配置BIOS、UEFI x64、UEFI IA32运行回归12/12全部通过。正式及最小化进程内核编译成功；正式构建新增ServiceRequests实例、代理函数及并发专项符号排除检查。SMP构建隔离通过，打包授权负向测试54/54通过。正常专项、超时专项及正式回归构建分别保护20、25、98项产物，哈希不变。
- Phase 5.4当前计划内受控多核调度及共享系统调用隔离专项完成。实际验证范围为隔离BIOS QEMU、固定亲和性独立整数进程、串行跨核抢占及Legacy x87/SSE迁移，以及BSP日志代理。正式部署仍保持BSP独占；不宣称任意应用生产级SMP、任意共享服务并发、并发浮点任务或真实硬件验收完成。请求状态机异常恢复已通过宿主测试，尚未执行真实QEMU代理异常故障注入。

### Phase 5.5：通用等待队列及事件通知（实施中）

- 首先建立独立固定容量等待注册表及事件代际协议，复用已验证的Scheduler WaitTicket和ProcessRegistry生命周期边界，不重复实现调度器。
- 等待注册必须覆盖事件先于注册、注册与停止提交之间、Blocked发布之后三个时间窗口。通知与超时竞争只能产生一个有效完成结果；旧事件、旧等待代次及已退休任务必须安全拒绝。
- 首个正式接入对象为现有TTY等待机制，保持现有SDK返回值、终端端点权限及输入输出行为。随后逐步迁移Socket、GUI IPC、ShellWorker、存储完成及定时器等待。
- IRQ上下文仅发布有界事件状态，不直接访问进程可变载荷、执行阻塞服务或回收进程。主上下文取得代际管理租约并提交唤醒结果。当前阶段不提前开放生产AP或改变低功耗硬件策略。

- Phase 5.5首先实现WaitRegistry固定容量等待元数据表，以TaskHandle、独立请求sequence、DispatchTicket、WaitTicket和资源代际Key标识一次等待。状态为Empty、Armed、Blocked、Completing。Armed阶段接收并保留通知，完成停止后提交Blocked；真实唤醒发布确认后才清除记录。
- 通知仅为重新检查资源状态的提示，不直接授予唤醒或资源回收权限。事件早于注册时由注册后的最终资源就绪检查覆盖；注册至停止提交期间由Armed通知锁存覆盖。等待超时沿用32位无符号时间差并限制最大等待跨度，避免计时器回绕比较错误。
- TTY继续采用BSP串行服务及单调不复用端点令牌；下一步将成功写入、消费和端点关闭转换为有界事件提示，不在TTY生产者路径直接调用进程唤醒。当前尚未完成宿主及真实内核集成验收。

- Phase 5.5 通用等待注册表宿主验收：wait-registry-test 5/5 PASS，覆盖 Armed 阶段通知保留、事件掩码过滤、任务及资源代际隔离、取消与终止清理、32 位时钟回绕、真实 Scheduler 停止与唤醒提交。
- 8 个宿主线程完成 1000 轮、8000 次竞争通知与完成请求，每轮恰好一个完成请求获胜。该结果仅证明等待元数据组件及宿主调度器集成，不代表正式内核设备等待路径已完成。
- 下一步以 TTY 为首个事件生产者，完成注册后 readiness 二次检查、Blocked 提交、事件驱动唤醒及终止清理；保留现有 ABI、超时和 EOF 语义。

- Phase 5.5 TTY 已接入通用 WaitRegistry：先注册再检查 readiness，停止提交时发布 Blocked，仅对收到通知或已到期的记录获取进程管理租约，唤醒提交前清除等待元数据，终止时取消等待，未解决的等待记录禁止资源回收。
- 当前验收：WaitRegistry 5/5、8000 次并发竞争、TTY 宿主七组测试通过；最小 AMD64 内核编译链接及 Multiboot2 检查通过。正式配置隔离镜像构建成功，98 个受保护产物不变；BIOS Desktop/Headless 有网及无网 4/4 通过，包含新增32轮 Ring3 阻塞终止及正常唤醒复用测试。UEFI 和 SMP 矩阵尚待重新验收。

- Phase 5.5 Socket 已接入通用等待元数据路径，与 TTY 共用 service_event_waiters 完成代际检查、通知消费、超时仲裁及调度器原子唤醒。lwIP 的连接成功、接收数据、发送确认、断开、监听接收及显式关闭仅发布事件提示，不直接调度进程。
- Socket 句柄代际不再回绕：27 位 generation 耗尽后永久退役对应端点槽。保留现有8端点容量、所有权与32位正数句柄 ABI。零超时 SocketWait 无就绪事件时仍返回0。
- 当前Socket集成已通过最小内核及正式lwIP配置编译链接、Multiboot2检查和WaitRegistry宿主5/5回归。真实TCP事件唤醒、SSH交互、Socket终止与句柄复用尚需独立运行验收，不能仅凭编译成功关闭Phase 5.5。

- Phase 5.5 SSH回归发现Phase 5.4遗留的管理租约嵌套问题：dispatch_one持有请求进程独占ManagementLease调用ShellWorker::start，后者通过Manager::inspect再次申请同一租约，导致合法exec请求被拒绝。
- 修复为分阶段获取租约：保存PID、TaskHandle及WaitTicket，释放原租约后执行Worker启动，再重新获取租约并验证完整请求身份，最后提交唤醒。未放宽生命周期独占约束或SSH授权规则。
- 修复后原失败Desktop BIOS SSH场景通过，包含合法认证、非法密钥及用户拒绝、命令执行、交互PTY、远程管理权限拒绝和连续会话恢复。正式部署及隔离内核哈希不变。双模式稳定性和完整固件矩阵仍待验收。

- Phase 5.5 最新TTY/Socket及ShellWorker租约修复正式配置回归：BIOS、UEFI x64、UEFI IA32共12/12通过；Desktop与Headless授权SSH及各60秒持续运行验收全部通过。Desktop空闲物理内存495040 KiB、Headless 503140 KiB，各四次采样保持一致，进程清单稳定。98个受保护产物哈希不变。生产调度仍保持BSP-only。

- Phase 5.5 AMD64 GUI IPC 已接入通用 WaitRegistry，使用独立且不可复用的附件代际，队列事件、Draw及detach仅发布通知。保留WaitEvent成功返回0、无限等待及附件失效返回PermissionDenied的ABI语义。
- GUI IPC新增32轮真实CPL3等待验收，覆盖空队列阻塞、KeyDown及Draw唤醒、重复通知、错误代际及虚假通知过滤、detach失效、带待处理通知的终止及物理页回收。最新BIOS Desktop/Headless有网及无网4/4通过，最小内核及正式配置编译链接通过，98个受保护产物不变。

- Phase 5.5 ShellWorker启动请求已迁移到WaitRegistry Source::Worker，使用PID、任务代际及dispatch代际绑定请求，Armed期间锁存工作通知，完成停止后由BSP主上下文取得唯一完成权并启动Worker。
- Worker创建期间不持有请求进程管理租约，完成后重新验证任务、等待票据及请求代际，再原子提交结果。由于创建具有副作用，提交异常不得重复执行，保留未解决记录并fail-closed。旧wake_blocked辅助函数已删除。
- 最新最小内核及正式lwIP配置编译链接通过，WaitRegistry宿主测试5/5再次通过，包含8000次竞争及1000个唯一完成者。Worker独立生命周期、完整网络等待专项及最终SMP回归仍未完成，Phase 5.5继续进行。

- ShellWorker迁移至WaitRegistry后的真实SSH回归通过：Desktop及Headless均完成合法认证、非法密钥及用户拒绝、exec、交互PTY、远程管理权限隔离和会话恢复。两种模式各60秒持续运行验收通过，总耗时170.8秒。Desktop空闲物理内存495032 KiB，Headless 503132 KiB，各四次采样完全一致，进程清单稳定，三个受保护部署及回归产物SHA256不变。
- 上述验收证明正常Worker启动及SSH交互路径可用，但尚不能替代启动请求取消、重复启动及等待代际复用专项。存储后端目前仍为BSP同步提交及有界硬件轮询，不宣称已经实现异步存储完成等待。

- Phase 5.5 ShellWorker独立生命周期专项通过：新增32轮真实CPL3测试，覆盖已通知但尚未执行的启动请求取消、正常启动完成、重复启动Busy拒绝、无权限请求拒绝，以及任务槽位复用、TTY端点与物理页回收。SeaBIOS Desktop/Headless有网及无网矩阵4/4 PASS，耗时39.5秒。隔离镜像构建耗时176.6秒，98项受保护产物SHA256不变。
- 下一步建立Timer等待，采用现有WaitRegistry和32位单调ticks超时仲裁，不提前改变PIT频率、IRQ路由、AP生产调度权限或电源管理策略。

- Phase 5.5 Timer等待已接入WaitRegistry Source::Timer，新增AMD64 SleepTicks syscall 65及SDK sleep_ticks接口，保留既有ABI编号。零ticks立即成功，正数等待使用相对单调时钟，最大跨度0x7fffffff ticks，拒绝超范围64位参数及非零保留参数。通知不能提前完成Timer等待，到期后由BSP统一完成仲裁及调度发布。
- Timer专项真实CPL3测试每场景32轮，包含8轮正常到期及24轮长等待取消，验证等待期间派发次数及CPU ticks不增加、实际硬件时钟推进、任务槽位复用及PMM恢复。SeaBIOS Desktop/Headless有网及无网4/4 PASS，耗时47.7秒；隔离镜像构建183.8秒，98项受保护产物不变。最小内核及正式配置编译链接通过，WaitRegistry宿主5/5再次通过。
- 当前Timer仍使用周期时钟及主上下文到期检查，不代表tickless、按需硬件定时器或低功耗策略已完成。后续继续Socket独立生命周期专项及存储完成模型。

### Phase 5.5 Socket独立运行验收（2026-12-28）

- 新增 `tests/x86_64/test_socket_wait_qemu.py`，使用隔离SLIRP网络和宿主127.0.0.1:18081回显服务。测试内核及应用独立存放于 `build/socket-wait-client/`。
- BIOS Desktop/E1000、Headless/E1000、Desktop/现代VirtIO-net、Headless/现代VirtIO-net全部通过（4/4），耗时分别为15.0、14.9、14.3、13.3秒。
- 每项执行32轮Ring3 Socket等待关闭、终止取消及物理页回收验收，合计128轮；真实TCP连接、回显、等待超时、非法用户地址复制保护、监听权限拒绝及过期句柄拒绝均通过。四项NetworkProbe均正常退出，exit=0、fault=0、dispatches=4。
- 测试配置修复：虚拟网关与guestfwd地址分离；允许宿主连接早于guest启动；现代VirtIO使用non-transitional设备（0x1041）。未为测试修改生产网络驱动。
- 独立镜像只包含NetworkProbe，普通应用模块自检因缺少标准应用而报告失败，不计为完整系统验收。Windows QEMU退出时出现WSAEventSelect警告，但专项全部通过。
- 此验收限于单BSP、BIOS、周期PIT及默认网络轮询模式，不代表UEFI、生产多核调度、设备中断或真实硬件验收完成。Phase 5.5继续实施Storage完成机制。

### Phase 5.5 Storage异步硬件完成基线

- VirtIO-blk新增单请求异步读取接口：submit_read、service_read_completion、inspect_read、collect_read、cancel_read及完成通知回调。正式Runtime每轮执行一次非阻塞完成检查。
- ReadCompletion绑定DeviceId、MediaGeneration及单调request sequence。硬件发布后取消进入Abandoned，必须取得有效完成或确认复位才能释放请求所有权；不确定状态继续隔离DMA。异步后端不保存调用者缓冲区指针。
- BIOS Desktop/Headless × 宿主只读/可写介质矩阵4/4通过，耗时37.8秒。累计640次异步硬件请求，其中320次正常收集、320次发布后取消；验证队列独占、通知唯一性、过期票据拒绝、缓冲区边界及物理页稳定性。
- 原有同步块读取、三轮停止重绑定及后台进程验收同步通过，四个4MiB临时RAW镜像SHA256均保持不变。
- ReadCompletion、WaitRegistry、PartitionTable、FAT32及VFS宿主测试通过。正式默认lwIP配置编译链接通过；关闭lwIP的完整构建存在memcpy/memset运行库依赖，尚待独立修正。
- 当前仅完成硬件异步读取后端及Runtime完成服务验收，尚未完成Storage与进程WaitRegistry的正式关联。现有FAT32/VFS同步读取接口保持不变；禁止将此结果扩大为完整异步文件系统或设备中断支持。

### Phase 5.5 Storage与通用等待队列集成验收

- Storage完成通知已接入正式AMD64 Manager的WaitRegistry，使用设备ID、独立请求sequence、介质generation、TaskHandle及WaitTicket联合验证。硬件完成与进程Ready发布分离，数据收集及用户复制仅执行一次。
- 受信任专项接口只允许预先配置的固定只读扇区，不接受用户提供的设备ID或LBA，不进入公开SDK。未授权进程调用被拒绝。
- 终止进程时取消等待与请求关联；已经发布的DMA请求由独立后端继续持有，不依赖原进程地址空间。未确认硬件停止时保留隔离资源。
- 最新BIOS Desktop/Headless × 宿主只读/可写介质4/4通过，耗时41.9秒。累计128轮Ring3等待生命周期和640次独立异步硬件读取，四个RAW镜像SHA256不变。
- 标准应用ABI、文件描述符权限、后台执行与回收、同步块读取及停止重绑定均通过该矩阵。最小AMD64探针独立编译链接通过。
- 当前真实硬件完成仍由BSP主循环轮询驱动，尚未切换到设备中断或Tickless。现有普通文件读取仍为同步VFS/FAT32路径。下一步强化专项授权隔离、补齐异步超时及DMA隔离故障验收，再执行最终综合回归。

### Phase 5.5 Storage故障处理与专项隔离最终验收

- 新增独立STORAGE_WAIT_FIXTURE构建配置，仅允许输出至build/storage-wait-fixture/x86_64。内部Ring3诊断授权、私有调用及故障注入均不进入正常生产内核。
- 打包要求显式--allow-storage-wait授权、指定内核及输出目录、Desktop与Headless双入口明确启用block_probe和runtime_probe，禁止冲突授权。
- 最新BIOS Desktop/Headless × 宿主只读/可写介质4/4全部通过，总运行耗时53.1秒。每项包含160次独立异步读取、32轮正常Ring3等待生命周期和2次故障等待，合计640次独立异步读取、128轮正常Ring3生命周期及8次故障等待。
- 完成观察丢失触发实际1000毫秒超时。确认复位后Ring3返回-110，DMA释放、逻辑介质失效，重新初始化获得新介质generation；复位确认丢失后Ring3返回-19，进程正常回收，DMA及PCI资源永久保留，禁止重新绑定。
- 故障注入执行真实设备复位及总线主控禁用，仅模拟完成观察与复位确认丢失，不故意维持活动DMA。所有临时RAW文件完整SHA256不变，设备隔离后后台执行及回收仍通过。
- 正常内核ELF符号及二进制标记检查通过，未包含诊断授权入口或故障注入代码。最终构建及打包隔离28/28通过，116项受保护产物SHA256不变，耗时50.1秒。
- Storage专项验收完成。当前仍为BSP轮询完成机制，普通FAT32/VFS读取仍为同步接口；不宣称设备中断、Tickless、完整异步文件系统或真实硬件支持已经完成。

### Phase 5.5 Storage最终混合固件矩阵

- Storage专项使用相同内核及完整7个标准应用重新生成Desktop/Headless混合镜像，El Torito目录确认同时包含BIOS与UEFI引导入口。
- BIOS 4/4、UEFI x64 4/4、UEFI IA32 4/4，合计12/12通过，运行耗时分别为64.3、58.6、61.1秒，总计184.0秒。
- 最终矩阵包含1920次独立异步读取、384轮正常Ring3等待生命周期及24次故障等待。其中12次确认复位后释放DMA并重新绑定，12次模拟复位确认丢失后永久隔离DMA。全部临时RAW镜像SHA256不变，后台执行和进程回收通过。
- 初次UEFI测试未进入内核，原因是独立ISO打包遗漏--efi-image参数；补齐现有EFI系统分区后全部通过，未修改Storage算法。
- 联合宿主回归发现历史smp_worker_freestanding_probe.cpp仍使用旧版单参数wait_and_execute接口，需要同步更新测试调用契约。当前综合回归尚未关闭。

### Phase 5.5 最终联合宿主回归

- 39个联合宿主Make测试目标全部通过，最终运行耗时5.2秒。
- 修复历史smp_worker_freestanding_probe.cpp测试入口，传入当前AP worker要求的scheduler_stack及PrivateResources引用，不修改生产SMP接口。
- 新增check_smp_worker_symbols.py，精确审核71个实际内核跨模块依赖符号，拒绝未审核依赖、宿主运行库依赖及关键执行路径缺失。检查器负向测试7/7通过。
- WaitRegistry 5/5、ReadCompletion 5/5、SMP Scheduler 13/13、ExecutionAuthority 4/4、ProcessLifetime 4/4、ProcessRegistry 3/3、ServiceRequest 4/4通过。
- 8000次竞争通知产生1000个唯一完成者；80000次真实宿主线程任务上下文迁移、80000次整数/x87/SSE上下文恢复及70000次并发AP服务请求通过。
- 分区、FAT32、VFS、块写入授权及持久事务回归通过，持久事务60/60个故障恢复场景通过。
- 宿主freestanding依赖检查不替代实际内核链接及QEMU多核执行验收，继续执行最终固件与SMP矩阵。

### Phase 5.5 最终生产配置与SMP综合回归

- 最新非SMP生产配置混合镜像构建及打包通过，耗时140.8秒，100项受保护产物SHA256不变。实际内核符号及二进制标记确认无SMP受控执行、Storage诊断授权及故障注入泄漏。
- 正式配置BIOS、UEFI x64、UEFI IA32分别4/4通过，合计12/12，覆盖Desktop/Headless各自的无网络及E1000网络运行场景，耗时166.1秒。
- 补充BIOS VirtIO设备验收4/4通过，耗时46.9秒，其中Headless无网络为重复基线。Desktop现代VirtIO GPU与VirtIO-net组合以及Headless现代VirtIO-net通过。
- 最终SMP正常矩阵8/8通过，覆盖Desktop/Headless及1、2、4、8 CPU，耗时58.7秒。累计300000次同步更新、30000次Ring0栈调用、352次定向IPI确认及22次跨核TLB确认。独立镜像构建耗时31.1秒，20项受保护产物不变。
- 最终TLB缺失确认超时矩阵6/6通过，覆盖Desktop/Headless及2、4、8 CPU，耗时52.5秒。每项故意缺失1次确认并保留6页资源，累计36页跨独立启动场景的预期保留。独立打包耗时11.5秒，25项受保护产物不变。
- 所有SMP与TLB专项结束后的生产可调度CPU数量仍为1，受控AP执行不代表正式生产多核调度已经开放。
- 剩余最终SSH持续运行、最新Socket独立网络专项回归、实际生产配置存储回归及构建打包隔离检查。

### Phase 5.5 最终验收闭环（2026-12-28）

- 宿主机39项Make测试目标全部通过，SMP Worker符号隔离负向测试7/7通过。
- 最终生产配置SSH Desktop/Headless各60秒持续运行验收通过，总耗时178.6秒。两种模式各4次物理内存采样完全一致，Desktop空闲495012 KiB，Headless空闲503112 KiB。进程清单稳定，严格主机身份验证、授权密钥、非法用户及密钥拒绝、交互PTY、共享ShellSession、会话恢复及远程服务管理权限隔离均通过。
- SMP构建打包隔离54/54通过，25项受保护产物SHA256不变；Storage等待构建打包隔离28/28通过，116项受保护产物SHA256不变。
- 最新Socket专项内核重新编译、链接及Multiboot2检查通过。修复宿主测试脚本QEMU标准输入输出继承问题，增加即时进度输出，清理已确认的残留专项QEMU进程。未修改内核验收条件。最终四项独立BIOS回归全部正常退出：Desktop E1000 15.6秒、Desktop现代VirtIO-net 14.6秒、Headless E1000 14.6秒、Headless现代VirtIO-net 13.4秒，合计58.2秒。真实TCP载荷回显、Ring3等待取消回收、随机数系统调用、复制保护及陈旧句柄拒绝均通过。
- 正常Storage内核独立Desktop/Headless镜像打包通过，均包含七个正式应用。BIOS普通块设备回归4/4通过，耗时36.9秒，覆盖宿主只读及可写RAW介质；数据验证、越界拒绝和全部RAW SHA256不变通过。
- Storage等待专项混合固件矩阵12/12通过，覆盖BIOS、UEFI x64、UEFI IA32及Desktop/Headless、宿主只读/可写介质；累计1920次异步请求、384次正常Ring3等待循环、24次故障等待验收。确认复位后安全释放与重新绑定，复位确认缺失时保留DMA及PCI资源并回收等待进程。
- Phase 5.5等待与完成通知机制验收完成。生产默认保持BSP单核调度、无未经授权的磁盘写入、无Storage诊断系统调用授权。SMP及Storage故障注入镜像仍严格隔离，仅用于QEMU验收。原有正式部署镜像未替换。
- 当前限制：普通VFS/FAT32路径仍使用同步读取；非lwIP完整内核构建存在既有基础内存函数链接依赖问题；真实硬件多核调度及低功耗能力尚未验收。以上限制不得解释为已完成正式生产SMP支持。
- 下一阶段：Phase 5.6，按需时钟、设备中断与低功耗。优先核对现有时钟源、时钟事件、等待截止时间、设备轮询及空闲路径，建立可测量的低功耗调度基础，不提前取消安全回退路径。

### Phase 5.6 实施起点：空闲时间统计及按需唤醒基础

实施状态：in_progress。当前AMD64运行时已经在无可派发进程时执行HLT，但尚无统一空闲时间统计或原子空闲进入协议。ClockEvent仍以100Hz周期事件维护既有调度tick ABI，Local APIC周期事件启用时保留独立PIT watchdog；HPET单调时间源依赖PIT参考进行故障检测。现有网络、串口管理、日志持久化、Storage完成及设备维护仍依赖主上下文服务机会。

实施顺序：第一步建立固定容量、无动态分配的空闲统计及最近等待期限查询，验证32位tick回绕、到期、通知和取消语义；第二步建立带中断状态检查的空闲进入协议及保守唤醒策略，使用现有周期中断验证真实HLT时间和后台任务进展；第三步建立服务期限与设备中断唤醒约束，再实施受控硬件单次定时事件；第四步处理IRQ目标CPU授权与回退，最后依据真实平台能力评估电源状态控制。

禁止将空闲统计等同于实际功耗测量，禁止仅因当前没有Ready进程就关闭周期时钟。未建立独立故障恢复与全部服务期限约束前，必须保留PIT参考、watchdog、100Hz tick ABI及生产BSP单核默认策略。

#### Phase 5.6 第一实施单元：周期事件下的安全空闲基础

- WaitRegistry新增锁保护的WakeSnapshot，提供被阻塞数量、有效通知数量、过渡状态数量及最近有限等待剩余tick。支持32位tick回绕；无限等待不产生有限截止时间，Timer通知不能缩短用户请求的睡眠期限。快照仅供决策，不授予进程访问或完成所有权。
- Manager新增可信BSP主上下文查询接口，不访问进程可变载荷。IdleAccounting使用固定容量64位计数器，记录HLT进入/返回次数、累计及最大空闲区间、观察时间、无效样本和延迟进入次数。
- IdlePolicy在待处理等待通知、到期、过渡状态、时钟tick变化、无效快照、IRQ关闭或周期参考不可用时拒绝HLT。实际AMD64运行时采用中断排除下的最终检查与连续STI/HLT/CLI序列，恢复原中断状态。现有i386路径保持不变。
- 宿主WaitRegistry 6/6、IdleAccounting 3/3、IdlePolicy 3/3均通过；WaitRegistry原有8000次并发通知/完成竞争仍产生严格1000个唯一完成者。最新独立AMD64内核完整编译、链接及Multiboot2检查通过，耗时16.9秒。
- 当前没有关闭或延长PIT/LAPIC周期。空闲统计属于HLT前后时间观测，包含中断返回开销及时间源分辨率误差，不代表精确C-state驻留或功耗。下一步执行真实QEMU空闲统计、周期唤醒和后台执行综合验收。

#### Phase 5.6 周期空闲真实QEMU基线

- 实际system_runtime.o反汇编确认两条编译分支均生成连续STI、HLT、CLI指令（机器码FB F4 FA），不存在编译器插入的中间指令。
- 新增独立构建入口sdk/build/build_idle_regression_images.py，生成build/runtime-acceptance/idle-regression下的Desktop/Headless混合固件镜像，保留生产配置专项隔离检查及七个应用内容验证。构建耗时176.8秒，102项受保护产物SHA256不变。
- BIOS正常周期空闲验收4/4通过，耗时48.7秒。Desktop有网及无网场景各94次HLT进入/返回，1000ms观察窗口内累计940ms空闲；Headless两种场景各97次进入/返回，累计970ms空闲。四项最大观测单次空闲10ms，无效样本均为0，延迟空闲进入均为1。
- 上述94%及97%仅为PIT时间源10ms分辨率下的短窗口HLT前后时间统计，不是CPU真实C-state驻留率、功耗降幅或长期负载性能指标。当前仍保留100Hz周期唤醒，不属于Tickless验收。

- UEFI x64周期空闲矩阵4/4通过，耗时59.6秒，观测空闲占比93%至97%；UEFI IA32矩阵4/4通过，耗时60.1秒，观测空闲占比95%至98%。补充现代VirtIO GPU及VirtIO-net BIOS矩阵4/4通过，耗时49.0秒，其中一个Headless无网络为重复基线。累计16次运行全部通过，15个不同配置，每项HLT进入与返回次数一致、无效样本为0。
- 周期空闲基础实施单元完成。下一实施单元建立统一服务截止时间约束与受控LAPIC单次定时事件。当前网络IRQ模式仍需要20ms接收watchdog，Storage异步完成仍依赖轮询，主上下文watchdog及HPET参考仍依赖PIT。不得将这些约束直接替换为无限等待。

#### Phase 5.6 独立单次事件最终验收

- 服务期限合并宿主测试3/3及LAPIC单次计数换算测试通过。实际单次事件接口保留PIT独占调度，要求已取得定时器所有权、无周期事件冲突、无遗留IRR/ISR向量及已验证的屏蔽停止状态。记录全部真实硬件交付，不使用软件去重掩盖重复中断。
- 首次普通QEMU测试发现空闲统计窗口为999862200ns，比要求少137800ns。实际LAPIC单次交付及取消已通过，根因是报告门控使用毫秒截断值，而统计使用独立纳秒起点。修复为共享同一纳秒起点及1000000000ns门控，未放宽任何宿主断言。
- 修复后独立混合固件镜像重新构建通过，耗时137.3秒，104项受保护产物SHA256不变。
- 最终UEFI x64普通QEMU矩阵4/4通过，耗时63.7秒；UEFI x64确定性矩阵4/4通过，耗时131.4秒；UEFI IA32确定性矩阵4/4通过，耗时130.9秒。最终源码累计12/12通过，48次预期单次LAPIC交付及12次取消，PIT始终保留调度所有权。
- 普通QEMU HPET空闲观测：Desktop为92.16%至93.57%，Headless为95.17%至95.46%；所有观察窗口均不少于1秒、进入与返回次数一致、无效样本为0。确定性虚拟时间结果与普通QEMU统计分别记录，不作为真实功耗比较。
- 下一步将真实网络超时、设备IRQ待处理状态、Storage未完成请求及周期服务约束纳入统一WakeDeadline。独立单次事件已通过验收，但尚未替代运行时周期唤醒，也未完成Tickless。

#### Phase 5.6 真实服务期限观测集成

- Link新增可选唤醒期限回调，E1000及VirtIO-net提供实际接收服务约束：默认轮询10ms，已启用IRQ模式保留20ms接收watchdog，待处理通知或故障产生立即服务提示。共享RX期限策略宿主测试2/2通过，查询不访问DMA描述符、不确认中断或改变设备所有权。
- lwIP使用实际sys_timeouts_sleeptime查询协议定时器，结合底层接收期限及尚未事件化的链路状态观察，保持10ms安全服务上限。Storage覆盖Submitted与Abandoned两种未完成DMA生命周期状态，保留1000ms超时及10ms完成观察约束。
- AMD64运行时已在本地IRQ排除下采集九类服务期限，并输出有界WAKE-PLAN统计。关闭的串口、无图形呈现及未绑定日志持久化不产生额外期限；仍依赖轮询的服务、PIT参考及watchdog保持保守上限。
- 最新独立内核完整编译、链接及Multiboot2检查通过，期限集成增量构建耗时10.2秒。新增独立混合固件构建与QEMU验收入口，不覆盖此前周期空闲及LAPIC单次事件镜像。
- 当前WakeDeadline仅进入真实运行时观测路径，不改变周期定时器和实际休眠期限。保守舍入产生的零剩余时间不能直接解释为可运行任务，避免忙等待。后续根据实际观测实现受控单次定时器在运行时的选择、取消、唤醒归因及周期回退。

- 真实服务期限独立混合固件镜像构建通过，耗时174.8秒，106项受保护产物SHA256不变。BIOS、UEFI x64、UEFI IA32各4/4通过，额外现代VirtIO设备配置4/4通过，总计16次运行、15个不同配置，耗时216.5秒。
- 所有场景服务期限快照完整，无立即期限样本、无无效空闲样本；最短观测期限9ms，最大10ms。无网络场景保持10ms约束，有网络场景实际lwIP定时器可将期限缩短至9ms。Desktop空闲观测93%至95%，Headless为95%至97%。
- 下一步受控运行时单次事件必须显式启用，并要求HPET有效、LAPIC校准完成且PIT独占调度。保留全部周期中断及watchdog，以验证期限驱动硬件唤醒本身，而非宣称减少中断或降低功耗。

### Phase 5.6：运行时 idle LAPIC one-shot 专项验收

- 新增 `idle_one_shot_authorization.h`、`idle_one_shot_policy.h`、`idle_one_shot_fixture.h`，通过独立编译宏、精确启动授权、已校准LAPIC、HPET参考及PIT所有权门控接入实际运行时HLT路径。武装前扣除计划采集耗时并预留100微秒编程余量；该余量不构成硬实时保证。HLT返回后在本地IRQ排除区间停止或取消事件，记录交付、提前中断、异常及周期回退统计。
- 宿主策略测试3/3、授权测试2/2通过。独立内核编译、链接及Multiboot2检查通过；Desktop和Headless ISO均完成七个应用及引导文件内容校验，108个受保护产物哈希未变化。
- QEMU运行时矩阵14/14通过：UEFI x64普通时间4/4、UEFI x64确定性时间4/4、UEFI IA32确定性时间4/4、VirtIO GPU及VirtIO-net组合2/2。所有配置均观察到实际运行时LAPIC交付及提前中断取消，生命周期和HLT统计守恒，无异常计数、武装拒绝或参考失效禁用。后台Ring3任务正常执行与回收。
- 本专项仍保留100Hz PIT调度与独立参考中断，不是完整Tickless实现。额外单次事件可能增加唤醒次数；QEMU HLT占比不代表真实硬件功耗下降。当前尚待完成独立打包负向测试、持续运行与正式配置回归，不将本专项结果扩大为生产环境或真实硬件支持。

- 运行时单次事件构建及打包负向隔离65/65通过，耗时87.5秒。其中20项构建配置拒绝、10项打包授权及路径拒绝、35项启动令牌变异拒绝，123项受保护产物SHA256保持不变。补齐VirtIO生命周期故障、MSI、网络IRQ丢失及中断风暴专项的构建互斥限制。
- 从14份实际QEMU串口日志汇总：2010次运行时单次事件武装，其中1025次真实交付、985次提前中断取消，另有80次周期回退。累计2090次HLT进入及返回，生命周期统计守恒；拒绝、异常及禁用计数均为0。
- 补充UEFI x64普通时间Headless有网及无网场景60秒宿主时间持续观察，2/2通过，耗时145.7秒。均完成初始运行时交付与取消验收，观察期间未发现异常退出、LAPIC安全停止失败、HPET运行时回退或未经授权的SSH响应。该观察尚不构成连续服务进度及全部事件生命周期的长期证明。
- 最新独立正式配置内核完整编译及链接通过，耗时13.2秒。修正宿主命令引号问题后，独立重新执行ELF符号、二进制字符串及Multiboot2检查，确认正式配置不包含运行时idle one-shot实验标记与授权入口。

#### Phase 5.6：IRQ亲和性与目标CPU授权

- 当前IOAPIC仅配置PIT、键盘及鼠标路由；PCI INTx仍限制为已验证的PIC电平触发路由。MSI/MSI-X采用物理xAPIC目标，现有设备处理器及向量注册表依赖BSP串行化。
- 首先统一目标CPU授权：仅允许逻辑CPU 0、BootstrapOnline状态、CPUID公布的BSP身份及实际LAPIC身份一致的物理目标。拒绝广播、超出xAPIC范围、未初始化拓扑、身份不一致以及所有AP状态。暂不允许设备中断迁移，不改变AP启动IPI、TLB shootdown及其他受控跨核消息的目标策略。
- IRQ目标授权宿主测试3/3、IOAPIC路由读回测试2/2通过。统一BSP授权已接入实际IOAPIC初始化、MSI/MSI-X目标解析及消息向量所有权检查。实际读取PIT、键盘、鼠标三条IOAPIC路由，核对物理目标、向量、投递模式、极性、触发及屏蔽状态，并恢复间接寄存器选择器。拒绝非BSP逻辑CPU目标，不执行中断迁移。
- 独立AMD64内核编译链接及Multiboot2检查通过。Desktop/Headless混合固件镜像构建耗时167.3秒，110项受保护产物SHA256不变。首次UEFI x64真实QEMU矩阵4/4通过，耗时60.8秒；三条路由读回、AP目标拒绝、PIT交付及后台任务执行回收均通过，周期空闲观测93%至97%，无无效空闲样本或不完整服务期限。
- 多处理器IRQ亲和性补充矩阵16/16通过：UEFI x64的2/4/8 vCPU各四组合，共12/12（183.6秒）；UEFI IA32的4 vCPU四组合4/4（62.0秒）。累计IRQ亲和性真实QEMU验收20/20。全部额外处理器保持Discovered状态，仅BSP在线，三条IOAPIC路由读回正确；HLT进入与返回一致，无无效样本或不完整服务期限。当前不代表AP设备IRQ迁移能力。
- 最新IRQ亲和性独立镜像通过UEFI x64真实PS/2交互专项，耗时26.0秒。QMP实际键盘与鼠标输入、Terminal启动、界面渲染、退出与资源回收全部通过，补齐PIT之外两条IOAPIC输入路由的真实设备交付验收。
- IRQ相关宿主综合回归10/10通过，覆盖APIC重定向编码、ACPI路由拓扑、CPU运行表、设备IRQ注册、MSI编码、消息向量生命周期、MSI-X表、PCI MSI能力解析、BSP目标授权及路由读回策略。此前APIC拓扑宿主链接失败由测试命令遗漏ACPI实现文件导致，补齐apic_topology.cpp、acpi_madt.cpp和acpi_tables.cpp后通过，未修改业务实现或降低断言要求。
- IRQ亲和性与真实VirtIO-net MSI-X组合专项4/4通过，耗时60.8秒。UEFI x64、4 vCPU下，Desktop和Headless有网场景均通过实际0x50向量MSI-X接收、延迟处理及空闲轮询抑制验收；两个无网对照场景亦通过。独立镜像构建耗时153.7秒，117项受保护产物SHA256不变。累计IRQ亲和性运行矩阵24/24，另有真实PS/2交互专项通过。设备IRQ仍由BSP独占。
- 最新IRQ亲和性内核的显式PIC与APIC安全回退矩阵12/12通过，耗时152.1秒，覆盖BIOS PIC、UEFI x64 PIC及BIOS APIC前置条件不可用三组配置，每组Desktop/Headless有网及无网。四个独立镜像构建耗时274.2秒，119项受保护产物不变，所有回退场景均未发布APIC路由，后台任务正常执行回收。
- 为刷新固定授权路径下的MSI及SMP专项，已将此前55项内核、ISO、配置及日志保存至build/phase56-baselines/pre-irq-affinity，逐文件SHA256验证通过并生成sha256.json。保留历史验收证据，不放宽现有打包授权路径。
- 最新普通PCI MSI专项混合固件镜像重新构建通过（165.8秒），58项正式产物及历史归档文件SHA256保持不变。UEFI x64、QEMU pc/q35机器及Desktop/Headless矩阵4/4通过（35.6秒），累计128次真实EDU设备MSI投递，EOI、禁止总线主控时拒绝、向量退役隔离及后台执行回收全部通过。新增BSP IRQ亲和性强制验收标记，确认使用最新源码。MSI打包负向隔离11/11再次通过（5.3秒）。
- 最新IRQ亲和性代码的正常SMP BIOS回归8/8通过（58.9秒），TLB缺失确认超时矩阵6/6通过（52.7秒）。新增真实BSP路由读回标记及顺序断言全部通过，原有AP启动、定向IPI、多核同步、任务迁移、共享服务代理及TLB验收保持有效。六个超时场景均保留6个物理页。正常SMP及超时镜像构建分别耗时38.8秒和7.4秒，受保护产物检查通过。
- BSP IRQ亲和性基础实施单元完成。仍不开放AP设备IRQ迁移，PCI INTx保持经验证的PIC路由，MSI/MSI-X保持BSP物理目标。

#### Phase 5.6：Storage完成中断与轮询安全回退（实施中）

- 首先建立受限的VirtIO-blk MSI-X完成通知机制。仅对异步读取启用完成通知，同步读取与默认配置保持轮询。ISR只发布有界完成提示，不执行用户缓冲区复制、进程唤醒、DMA释放或设备复位。
- 主上下文继续独占used ring验证、请求代际、状态字节检查、完成发布与回收。保留现有1000ms请求超时及10ms完成观察上限。任何中断解绑或复位确认不确定，均不得释放DMA资源；设备身份丢失时禁止访问原设备MMIO。

- 独立STORAGE_IRQ_FIXTURE编译配置及专用输出路径已实现，复用Storage等待专项授权并额外要求两个GRUB入口均唯一指定yuanxiangos.storage_irq=msix和yuanxiangos.irq=apic。正常内核不包含Storage IRQ专项入口，默认继续轮询。
- 实际MSI-X完成通知接入异步读取、请求代际提示和Runtime唤醒期限。ISR不消费描述符；BSP主上下文独立验证used ring、状态、长度及设备身份。未收到通知时保留10ms轮询和1000ms请求超时。
- 最终UEFI x64与UEFI IA32各4/4通过，覆盖Desktop/Headless及宿主只读/可写介质。八组严格计数验收均为159次中断提示对应已验证完成及1次主动抑制中断后的轮询完成，累计1272次中断提示完成及8次轮询回退。全部RAW镜像SHA256不变。
- 每组完成32轮Ring3等待生命周期、3次正常停止重绑定及2次故障等待。确认复位后释放DMA并取得新的介质generation；复位确认丢失后永久隔离DMA并拒绝重绑定。各组5次MSI-X启用均成功，无IRQ解绑确认失败。累计256轮Ring3生命周期、24次正常停止重绑定及16次故障等待通过。
- Storage MSI-X专项构建和打包隔离28/28通过，原Storage等待隔离28/28回归通过，两套验收各检查134项受保护产物SHA256不变。最新正常AMD64独立内核完整编译、链接、未定义符号及Multiboot2检查通过，无Storage IRQ及WAIT专项标记。
- Storage MSI-X受控实施单元通过上述验收，但仍属于独立诊断配置，不代表生产默认已启用磁盘中断，也不代表真实硬件、IRQ解绑故障注入或完整异步文件系统已验收。下一步完成CPU及固件电源能力只读评估、正式配置综合回归和Phase 5.6边界确认。

#### Phase 5.6：CPU及固件电源能力只读评估

- 新增cpu_power_capabilities.h和acpi_power_capabilities.h，分别识别Intel/AMD CPUID电源特征及经过校验的FADT元数据。能力声明不构成电源控制授权。CPU宿主测试4/4、ACPI宿主测试3/3通过，实际cpu_topology.o反汇编仅发现CPUID，无RDMSR、WRMSR、MONITOR或MWAIT指令。
- 新增三个宿主Make测试入口，与WaitRegistry 6/6、ReadCompletion 5/5联合执行通过。Storage IRQ策略3/3继续通过。
- 最终正常配置独立混合镜像构建通过，耗时180.3秒，120项受保护产物SHA256不变。BIOS、UEFI x64、UEFI IA32各4/4通过，补充VirtIO GPU及VirtIO-net矩阵4/4通过，累计16次运行、15个不同配置，耗时216.7秒。
- 最终正常配置HLT短窗口观测为92%至97%，全部进入与返回次数一致，无无效样本或不完整服务期限；期限范围9至10ms。八个UEFI场景均成功读取FADT，C1声明存在，C2及C3延迟字段均为0x0FFF，不据此启用深度空闲状态。
- QEMU max虚拟CPU报告AMD厂商标识及hypervisor标志，未报告本次检查的AMD温度、硬件P-state、Boost及CPPC能力。BIOS环境未取得可信FADT。继续保留HLT及100Hz参考事件，不执行AML、不主动切换C-state/P-state、不读取未经验证的温度或能量寄存器。真实平台功耗及温度尚未测量。

### Phase 5.6 基础能力验收闭环及后续边界

- 已完成通用等待期限、原子HLT空闲进入、空闲统计、九类服务唤醒期限、受控LAPIC单次事件、BSP IRQ亲和性、Storage MSI-X完成通知及CPU/ACPI电源能力只读评估。
- 正常配置继续采用BSP单核调度、100Hz周期参考及安全轮询回退。受控SMP、运行时单次事件及Storage MSI-X诊断仍保持独立构建与授权隔离。
- 完整Tickless、生产多核调度、生产Storage中断、深度C-state/P-state控制、真实温度及功耗测量均未完成生产验收，保留为后续平台专项，不将QEMU结果扩大解释为真实硬件支持。
- Phase 5基础设施达到进入Phase 7管理与应用生态开发的条件。Phase 6原生容器路线保持取消。

### Phase 7 实施顺序

1. Server Manager：复用现有五类服务注册表、系统查询、权限及审计接口，建立统一管理客户端和只读状态查询，再增加经过授权的服务控制。
2. 轻量HTTP：独立Ring3服务、有界请求解析、连接生命周期、超时和资源限制，默认不开放监听。
3. Web管理：建立明确身份会话、角色授权、TLS、请求速率限制及审计；禁止未经认证的管理操作，不将明文HTTP作为远程管理部署方案。
4. Update服务：先实现独立镜像校验、签名验证、版本及回滚策略，再实施受控更新和恢复启动。禁止默认写入真实磁盘及LattePanda现有Ubuntu eMMC。
5. 执行宿主、Ring3、网络、混合固件、安全负向及资源回收综合验收，再根据实际应用需求评估动态链接、POSIX兼容及异构计算扩展。

### Phase 7.1：Server Manager统一管理客户端、状态查询及授权控制验收

状态：已完成本阶段实现及QEMU验收，进入Phase 7.2。

- 新增SDK `server_snapshot.h` 和 `server_client.h`，复用现有Service ABI 51/52/53及内存、进程、网络查询接口，不新增系统调用，不扩大进程能力掩码。
- `server status` 聚合SSH、Network、Logging、Identity、Watchdog服务状态、物理内存统计、进程列表及IPv4网络状态。各项为顺序观察，不承诺跨服务原子快照。
- 服务容量8、进程容量16；拒绝重复服务ID及名称、非法名称、错误ABI版本、状态越界、重复或零PID、非法内存统计及非法网络状态。必要查询失败时不发布部分结果；可选网络查询失败时明确报告不可用或权限拒绝。
- Pacific Terminal、Headless COM1及共享ShellSession统一使用ServerClient；ServiceClient继续负责service list/status/start/stop。保留sshd兼容命令和原有异步控制语义。
- 可信Terminal通过原有可执行文件身份校验获得ServiceInspect/ServiceControl；SSH ShellWorker仍无管理能力，远程server status和四类service命令均被拒绝。普通ps/free/netstat/ls及PTY操作不受影响。
- 本地串口管理仅在显式授权的Headless配置下启用；默认关闭及冲突配置均拒绝管理输入。控制请求继续由真实服务管理器执行并记录有界审计，客户端解析不授予权限。
- 新增BSP主上下文进程快照接口，使用现有ManagementLease保护每个进程代际和生命周期，不读取未获得租约的进程载荷，不开放新的用户授权路径。
- 修复无lwIP配置链接失败：将原先仅由lwIP链接的freestanding C运行库纳入AMD64公共构建目标，避免重复定义，保留原实现及禁止编译器递归替换的编译约束。LWIP_EXPERIMENTAL=0和正常lwIP内核均链接成功，nm -u无未解析符号。

验收结果：

- 初始综合宿主回归10个Make目标全部通过，最终管理客户端、快照、注册表、审计、能力及串口策略7个Make目标全部通过；新增两项专项测试覆盖异常响应和授权分离。
- Terminal与ShellWorker均通过freestanding编译及无外部符号链接检查。
- Server Manager真实QEMU SSH专项6/6通过：Desktop UEFI x64 APIC本地管理；Headless BIOS本地管理；Headless UEFI x64 APIC VirtIO-net本地管理；Headless BIOS串口默认关闭；Headless UEFI x64 VirtIO-net冲突拒绝；Headless UEFI IA32 APIC本地管理。
- 验证真实SSH停止、重启、新PID、原主机身份保持、非授权远程管理拒绝、正常认证、错误密钥和用户拒绝、审计及Terminal/Worker资源回收。
- 最新正常运行时矩阵12/12通过，覆盖BIOS、UEFI x64、UEFI IA32及Desktop/Headless、无网卡、E1000、VirtIO-net环境。
- Desktop和Headless SSH各60秒持续运行测试2/2通过；Headless四次采样的空闲物理内存均为503072 KiB。
- 正式混合镜像构建99.4秒，大小59553792字节，通过ELF64、Multiboot2、BIOS、UEFI及GPT结构检查。专项回归前后四项正式产物SHA256一致：
  - yuanxiangos-hybrid.iso: C3F197629795DBF51B86A6F9C294C0523E622B9DFAEC8D197017C9D384FCDE4D
  - kernel.bin: 5EFD1C0C6409DC366269E036B85B07F7D2E1715CC7E98A9E3573DA6273BEEC2D
  - Terminal.gapp: 0F7383EF332A1D378EFEB558DA1262FB715D1F3A984929889EB37BFEC5BBE6F9
  - ShellWorker.gapp: C0B94222F6523F547F91BD8C949ACD10C0679A141DE43DBFAB27C8E069F3B6C3

边界：本阶段不开放远程管理权限，不提供HTTP/Web管理端点，不新增TLS或远程身份会话；生产调度仍为BSP-only。无lwIP配置已验证编译和链接，未单独验收其串口运行时状态查询。真实硬件尚未验收。完整历史专项故障矩阵不因本阶段普通回归通过而视为重新通过。

### Phase 7.2：独立Ring3轻量HTTP服务及有界协议解析验收

状态：已完成本阶段实现、正式构建集成及宿主和QEMU验收。

- 新增独立静态AMD64 ELF64后台应用HTTPService.gapp，不作为GUI应用发现，不授予服务检查或控制能力。HTTP作为第六类服务纳入统一服务注册表，依赖Network服务。
- 默认关闭监听，仅唯一显式yuanxiangos.http=on允许8080端口监听。重复、冲突及非法启动授权均保守拒绝，管理控制请求不能覆盖禁用策略。
- HTTP请求头容量2048字节、单行256字节、Header数量24、路径128字节、响应512字节。仅支持受限HTTP/1.0及HTTP/1.1的GET和HEAD，公开路径仅/及/health。管理路径返回404，不支持请求体、Transfer-Encoding、Keep-Alive、流水线或协议升级。
- 单个活动请求，请求头绝对期限300 ticks，响应发送及完成确认各200 ticks。超时和失败进行有界资源回收。新增SocketFinish syscall 66处理发送确认后的协议资源所有权转移，保留SocketClose强制关闭语义。
- ListenerAuthority容量2，SSH和HTTP拥有独立固定端口授权。可信监听路径允许受控SO_REUSEADDR，不强制回收TIME_WAIT资源。出站连接清除监听专用复用标志。SocketAccept保持权限校验优先，非授权调用返回PermissionDenied，保留既有用户ABI。
- 最新HTTP专项18/18、HTTP与SSH共存3/3、SocketWait真实TCP专项4/4、正式ISO直接默认关闭3/3、正式八应用普通运行12/12、SSH持续运行2/2及最终宿主Make目标9/9全部通过。累计128轮SocketWait生命周期、192次额外HTTP健康检查、9次HTTP重启及3次SSH重启通过。
- 正式AMD64混合ISO包含8个标准应用，大小59572224字节，支持BIOS、UEFI x64及UEFI IA32。正式产物五项SHA256在最终验收后保持一致，Phase7.1历史基线四项已经归档验证。
- 详细构建、验收结果、镜像哈希及安全边界见docs/YUANXIANGOS_PHASE72_ACCEPTANCE.md。

边界：当前HTTP服务不提供TLS、Web身份会话、角色授权、远程管理API或速率限制，禁止将明文HTTP作为远程管理部署方案。真实硬件尚未验收。下一阶段为Phase 7.3 Web管理安全基础设施。

### Phase 7.3 Web Management验收完成

独立Ring3 HTTPS管理服务已在隔离实验镜像中完成实现及真实网络验收。服务通过受限SDK接口读取系统状态，内核继续负责进程能力、监听授权、socket所有权、私有配置和时间观测边界。

- 支持浏览器登录、会话确认、只读状态查询、刷新及注销。
- TLS严格认证关闭与浏览器显式确认路径保持独立，未经确认的登录令牌不能获得授权。
- BIOS/UEFI、Desktop/Headless、E1000/Virtio-net及真实Chromium浏览器均已有验收证据。
- 实验配置、合成UTC及所有权探针不进入普通内核；正式构建产物保持原始SHA256。
- 生产HTTPS仍保持关闭，等待正式许可证、可信UTC及安全部署条件满足。

详细证据见 YUANXIANGOS_PHASE73_ACCEPTANCE.md。下一阶段为Phase 7.4 Update服务、镜像签名校验及恢复启动。

### Phase 7.4：Update签名验证、持久事务及恢复执行基础设施验收

状态：隔离实验实现及专项验收完成，生产更新保持禁用。

- Security层：Ed25519签名及SHA256载荷摘要验证，固定格式清单、用途隔离、版本约束和失败关闭策略。内核实验链接仅保留签名验证能力，不包含签名或密钥生成入口。
- Services层：持久更新日志及有界事务状态机，活动槽、候选槽、试启动次数和修订号一致性检查；候选发布、健康确认及回退均依赖持久状态。
- Storage层：独立64MiB实验介质，候选写租约绑定设备代际和持久Writing状态；保护活动槽及恢复区域，执行写入、Flush及完整读回验证。
- Runtime层：独立签名执行监督器通过正常CPL3调度运行已确认、候选及恢复ELF，检查退出状态、进程回收及物理页恢复。仅明确确认模式及当前有效候选试启动能够提交确认。
- 构建层：区分普通内核、签名验证实验、存储实验和签名执行实验。实验启动参数、产物路径及打包权限严格隔离。
- BIOS/UEFI真实存储验收18次启动、签名Ring3执行验收30次启动、执行实验负向打包15/15全部通过；每阶段完整磁盘比较及受保护生产产物哈希检查通过。

边界：此阶段证明签名可执行载荷的持久A/B生命周期，不代表完整OS内核A/B启动或UEFI Secure Boot。生产更新、正式信任根、可信硬件防回滚和真实硬件部署仍未开放。禁止未经授权写入LattePanda现有Ubuntu eMMC。

详细证据见docs/YUANXIANGOS_PHASE74_ACCEPTANCE.md。下一阶段为Phase 7.5综合安全回归、资源生命周期验收及文档更新。

### Phase 7.5：综合安全及资源生命周期验收

当前普通AMD64内核跨层回归通过：

- Host Makefile全部72/72测试目标通过。
- lwIP及无lwIP普通内核均成功链接，通过Multiboot2及未解析符号检查；20类实验标记与5类更新/Web实验符号未进入普通内核。
- BIOS、UEFI x64及UEFI IA32真实运行时矩阵12/12通过，覆盖Desktop/Headless、无网卡、E1000及Virtio-net。
- SSH真实综合场景6/6通过，包括Desktop和Headless各60秒持续运行、HTTP/SSH独立监听及重启、可信Terminal管理、串口默认关闭和冲突拒绝。
- 持续运行期间两种模式各四次物理内存采样完全一致，进程清单保持稳定。
- 综合证据目录build/phase75-regression，详细报告见docs/YUANXIANGOS_PHASE75_ACCEPTANCE.md。

Phase 7管理及服务生态在当前定义的隔离实验和普通运行验收范围内完成。生产HTTPS与Update仍未开放，生产SMP、完整tickless、Storage中断完成及深度CPU电源控制保持既定保守边界。后续真实硬件部署必须独立验收，不得覆盖现有Ubuntu eMMC。

### Pacific Files 应用启动修复（2026-12-29）

- 修复Files将所有非目录条目直接交给文本预览的问题。
- 新增FileOpenPolicy，区分目录、普通文件、已注册桌面应用及不可启动的.gapp文件。
- UserApplication::registered_id_for通过原始不可变FS::Entry身份查找已注册GUI应用，检查描述符归属及Launcher资格，不通过文件名或扩展名授予执行权限。
- /Applications中的CounterUser.gapp、ColorDemo.gapp及Terminal.gapp通过ApplicationManager正常启动Ring3进程；重复打开激活已有实例，不重复创建进程。
- Counter.gapp旧版Ring0兼容测试模块、UserProbe.gapp及SSHService、ShellWorker、HTTPService等后台程序不允许通过Files启动，也不进入文本预览。
- 普通文本预览及目录导航保持原有行为。鼠标、键盘Enter及右键Open共用文件类型分发入口。
- Terminal的管理能力继续由实际可执行文件身份校验授予，不因Files启动而扩大授权。
- Host文件打开策略测试通过；BIOS及UEFI x64真实QEMU鼠标专项通过，三个桌面应用的CPL3启动及内存回收均成功。BIOS另外验证键盘Enter及单实例激活。
- 独立验收镜像：build/files-launch-regression/desktop.iso。UEFI证据：files-input-pqswxpqm；BIOS证据：files-input-e_xk9orq。原正式内核、普通ISO及用户SSH私有ISO哈希保持不变。
- 用户需关闭现有虚拟机后重新执行build.bat grubiso或build.bat sshhybridiso，将修复编译进对应正式镜像。

### Pacific Files 文件图标与类型显示

- 新增 kernel/apps/file_display_policy.h，将文件显示分类与 FileOpenPolicy 执行授权严格分离。
- Application：蓝色显示器图标，适用于已注册且允许启动的桌面应用。
- Service：紫色齿轮图标，适用于 SSHService、HTTPService、WebManagement。
- System：灰色锁图标，适用于 ShellWorker 内部系统进程。
- Diagnostic：绿色诊断放大镜图标，适用于 Counter 和 UserProbe 测试程序。
- Text Document：蓝色文档图标；Folder：黄色文件夹图标。
- 未知或未注册的 .gapp 显示为 Package，其他普通文件显示为 File。
- 所有图标通过现有 VGA 原生绘图接口实现，无 Emoji 字体或外部图像资源依赖。
- 保留实际文件名、目录结构、点击区域和启动授权。列表宽度达到 280 像素时显示 Type 列，达到 420 像素时同时显示 Size (B)，窄窗口优先保留图标及文件名。
- Host file-open-policy-test 和 file-display-policy-test 均通过，覆盖已注册应用、后台服务、内部程序、未知包、伪造文件身份及普通文件分类。
- BIOS 和 UEFI x64 真实 QEMU 六类图标截图验证通过，同时通过三个桌面应用启动、后台程序拒绝、普通文件预览、键盘操作、单实例及资源回收回归。
- 图标截图测试使用前景轮廓比较，避免圆角抗锯齿与选中行背景混合导致误判。
- 独立验收镜像：build/files-display-regression/desktop.iso。
- BIOS 验收证据：build/files-display-regression/files-input-jyvihcts。
- UEFI 验收证据：build/files-display-regression/files-input-d5fpqchk。
- 验收镜像 SHA256：96363E96848D2C40AE5062CBF015B7DB97B2B3F21D917AB5140CAC53294F07D9。
- 正式内核、正式混合 ISO 和 SSH 私有 ISO 的 SHA256 均与修改前一致。
