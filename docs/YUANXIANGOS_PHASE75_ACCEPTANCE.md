# YuanxiangOS Phase 7.5 综合安全与资源生命周期验收

## 1. 验收范围

基于Phase 7.1至7.4已完成的管理服务、HTTP、隔离HTTPS及签名更新实验基础设施，对当前普通AMD64内核实施跨层安全及资源生命周期回归。历史专项结果独立保留，不视为本阶段全部重新执行。

## 2. 宿主回归

- tests/x86_64/Makefile中72个现有-test目标全部重新编译并通过，耗时48.5秒。
- 输出目录：build/phase75-regression/host。
- 覆盖服务注册表、客户端、审计、串口管理、VFS、描述符所有权、FAT32、持久存储、CPU资源、调度上下文、SMP所有权、等待机制、网络监听授权、HTTP解析、RTC、TLS有界内存和更新执行启动策略。
- PersistentStore：512处单字节损坏测试及60/60事务故障恢复通过。
- SMP同步：100000轮发布往返；CPU-local上下文800000次更新；调度器1000轮唤醒/终止竞争；进程生命周期及注册表各80000次所有权访问通过。
- TLS有界内存：1000次复用循环通过。

## 3. 普通内核构建与实验隔离

- 当前源码分别以默认lwIP及LWIP_EXPERIMENTAL=0构建成功，两套内核均通过Multiboot2验证及未解析符号检查。
- 普通内核检查20类实验标记及5类更新/Web实验符号，均未检出。
- 独立构建目录：build/phase75-regression/kernel及kernel-no-lwip。
- 新增sdk/build/build_phase75_regression_images.py，生成独立Desktop和Headless混合ISO，使用当前普通内核及现有八个正式应用，保留旧正式产物不变。
- 打包完成后10项受保护正式内核、ISO及应用产物SHA256一致。

## 4. 真实普通运行时矩阵

新增tests/x86_64/test_phase75_runtime_qemu.py，复用现有运行时断言，全部12/12通过，耗时201.9秒。

| 固件 | Desktop无网络 | Desktop有网络 | Headless无网络 | Headless有网络 |
|---|---|---|---|---|
| BIOS | PASS | E1000 PASS | PASS | E1000 PASS |
| UEFI x64 | PASS | Virtio-net PASS | PASS | Virtio-net PASS |
| UEFI IA32 | PASS | Virtio-net PASS | PASS | Virtio-net PASS |

- 全部启动日志均未出现Update、WebManagement、TLS或BlockWrite专项实验标记。
- 证据位于build/phase75-regression。

## 5. SSH持续运行及HTTP共存

- test_runtime_ssh.py新增--phase75-regression选项，使用当前独立普通内核及正式应用。旧测试默认行为不变。
- BIOS Desktop和Headless各60秒SSH持续运行，两组全部通过。每组四次内存采样完全一致，进程清单保持稳定。
- Desktop空闲物理内存494952 KiB；Headless空闲物理内存503052 KiB。
- 真实SSH授权认证、固定主机身份、错误密钥和用户拒绝、交互PTY、共享ShellSession及非授权远程服务管理拒绝通过。
- UEFI x64 Headless、APIC及Virtio-net环境下HTTP/SSH共存通过：三次HTTP重启、一次SSH重启、独立监听所有权、另一服务PID保持、远程管理拒绝、HTTP审计及SSH主机身份保持。
- SSH证据保留于build/phase75-regression/ssh，实际私有部署使用临时密钥及本地回环转发，不生成可公开分发的密钥镜像。

## 6. 尚未纳入生产开放的能力

- HTTPS管理仍需正式wolfSSL许可证、可信UTC及安全部署条件。
- Update仍为隔离实验，已验证实际签名Ring3可执行载荷的持久A/B生命周期，不等同于完整OS内核A/B启动、生产信任根或UEFI Secure Boot。
- 生产SMP调度、完整tickless、生产Storage中断完成及深度CPU电源控制保持原有保守边界。
- 尚未完成LattePanda真实硬件验收，不授权写入现有Ubuntu eMMC。

## 7. 最终管理权限回归

- UEFI x64 Desktop、APIC及可信Pacific Terminal服务控制通过。
- BIOS Headless串口管理默认关闭及冲突授权拒绝两项通过，SSH正常运行不受影响。
- 本阶段SSH相关六个真实QEMU场景全部通过，包括两组持续运行、一组HTTP共存及三组管理授权回归。
- 非授权远程服务枚举、检查及控制保持拒绝，普通ShellSession命令及PTY保持可用。
- git diff --check退出码0，仅有原工作区LF/CRLF转换提示，无补丁空白错误。
- 历史Phase 7.3及7.4独立专项证据分别保留于YUANXIANGOS_PHASE73_ACCEPTANCE.md及YUANXIANGOS_PHASE74_ACCEPTANCE.md，不将历史结果冒充本阶段新增测试。

## 8. 最终产物SHA256

| 产物 | SHA256 |
|---|---|
| build/x86_64/yuanxiangos-hybrid.iso | C2378AE396779A1944489D9900EE1876EAA38FB1B361D4E4F93642E6395608E5 |
| build/x86_64/kernel.bin | 0802F6936A841E55DD0649D653E65E7E35C074CBF3415CFDA04293B11A3F686E |
| build/phase75-regression/kernel/kernel.bin | 7A15D72C3E61158C2C2FFDB08FCCD36154A8F7F952CDA16E4945312132C00BE3 |
| build/phase75-regression/kernel-no-lwip/kernel.bin | CA327D1F04A75532E5A3A373B178DDD926BA323FBCE6A07040BA2CCC92DD71EC |
| build/phase75-regression/desktop.iso | A05D2DA6527D7FA62AE8712DED5B7A8624A4645A677FFC458488FB719ABC6FE3 |
| build/phase75-regression/headless.iso | 70B414A74F04C1832C866F7A1637F2CBF39D444F33766A11461768BB1B2CE80D |

原正式ISO及内核与阶段开始前基线完全一致。Phase75产物为当前源码的独立回归构建，不覆盖正式发布镜像。

## 9. 最终结论

Phase 7.5综合验收完成：Host 72/72、普通运行时12/12、SSH及服务管理6/6全部通过，两套普通内核及独立混合ISO验证通过。Phase 7在已定义的基础设施及隔离实验范围内完成。保持生产HTTPS和Update关闭，不扩大既有安全授权边界。
