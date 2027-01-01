# YuanxiangOS Pacific Counter App 测试报告

## 1. 实现结果

Counter 已作为 Application Framework V1 的独立内置应用接入 YuanxiangOS。

- AppId：4。
- 应用类型：NormalWindow。
- 默认窗口：400×320，紧凑窗口：320×260。
- 使用 Application::state 保存私有计数及鼠标交互状态。
- 使用 AppServices 绘图，不直接访问 VGA 或 framebuffer。
- 支持增加、减少、重置、负数显示以及有符号 32 位整数边界保护。
- 支持标准、紧凑、窄屏和极小尺寸降级布局。
- 已接入 Dock、启动菜单、窗口管理和应用生命周期。

## 2. 构建与运行环境

- 编译环境：WSL2 Ubuntu，GCC/G++、NASM、LD。
- 运行环境：Windows QEMU 11.0.50。
- 实测分辨率：1920×1080×32-bit。
- Framebuffer Pitch：7680 Bytes。
- Framebuffer 地址：0xFD000000。
- 内核大小：约 110 KiB。
- 正式镜像：build/yuanxiangos.iso。

内核编译、链接、Multiboot 检查、未解析符号检查及 GRUB ISO 内容一致性检查均通过。串口输出确认 [FB] READY。原有 idt.cpp 存在未使用变量警告，不影响本次构建。

## 3. 实际 QEMU 验证

以下结论依据实际 QMP 鼠标输入及 framebuffer 截图，而非仅依据测试脚本退出码。

| 测试项目 | 实际结果 | 状态 |
| --- | --- | --- |
| Pacific 桌面启动 | 正常显示四个 Dock 图标 | PASS |
| Dock 启动 Counter | 正常创建 Counter 窗口，初始值为 0 | PASS |
| Increase | 连续点击后显示 1、3 | PASS |
| Decrease | 从 3 减少至 2 | PASS |
| Reset | 从 2 重置为 0 | PASS |
| 负数显示 | 从 0 减少至 -1 | PASS |
| 鼠标悬停 | 按钮颜色正确变化 | PASS |
| 鼠标按下 | 显示深蓝反馈，尚未改变数值 | PASS |
| 右键点击 | 计数维持 -1 | PASS |
| 窗口外释放 | 计数维持 -1 | PASS |
| 后续有效点击 | 正常从 -1 增加至 0 | PASS |
| 最小化 | 窗口隐藏 | PASS |
| Dock 恢复 | 计数仍为 2 | PASS |
| 最大化 | 客户区重新布局 | PASS |
| 恢复正常尺寸 | 计数仍为 2 | PASS |
| 关闭窗口 | Counter 窗口消失 | PASS |
| 重新启动 | 新实例计数为 0 | PASS |

## 4. 尚未单独验证的项目

- INT32_MIN、INT32_MAX 实际边界注入测试。
- 240×176、200×160、140×100 客户区专项测试。
- 640×480、1280×720 分辨率实机或虚拟机测试。
- 中键、按下期间失焦、重复 MouseUp、PointerCancel 独立测试。
- 启动菜单启动、跨应用焦点切换及 Terminal、Files、About 完整回归测试。
- VirtualBox 和物理硬件运行测试。

上述项目已有相应实现或测试设计，但本次不标记为通过。

## 5. 测试产物

- test_counter_qemu.py：QEMU QMP 自动输入及截图脚本，当前使用 1920×1080 固定测试坐标。
- build/counter-test/interaction_review.png：计数及交互截图汇总。
- build/counter-test/lifecycle_review.png：生命周期截图汇总。
- build/counter-test/serial.log：Framebuffer 初始化日志。

## 6. 结论

Counter 核心功能、Dock 启动、基本鼠标交互及窗口生命周期已完成实际 QEMU 验证。第一阶段应用开发达到基本可用状态，尚未完成全部专项覆盖和跨分辨率回归验收。
