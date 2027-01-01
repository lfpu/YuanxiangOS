# YuanxiangOS Network and SSH Architecture

## 1. Validated network foundation

The AMD64 experimental network build uses lwIP 2.2.1 with NO_SYS=1, bounded memory pools, the existing PIT clock and the kernel main-context polling loop. Intel 82540EM (8086:100e) is the first implemented Ethernet adapter. The Link interface separates Ethernet frame transport from IPv4 and TCP.

QEMU tests have passed ARP, ICMP, static IPv4 configuration, DHCP address/netmask/router/DNS acquisition, TCP closed-port resets, three-way handshake, bidirectional payload, retransmission and graceful FIN/ACK closure. These tests do not establish physical NIC compatibility or Internet access.

The TCP echo service on port 18080 is a development-only test enabled by LWIP_TCP_TEST=1. It is not an SSH server and must not appear in a release image.

## 2. Native Wi-Fi requirements

The first physical Wi-Fi target is the LattePanda RTL8723BS SDIO adapter, subject to actual device enumeration. PCI SD host discovery is only an initial diagnostic. ACPI enumeration, host clock and power control, SDIO command transport, function discovery, firmware upload, interrupt handling, 802.11 scanning, association and WPA2 authentication remain necessary. Do not assume that a simulated PCI SDHCI controller represents the physical LattePanda SDIO controller.

Wi-Fi should expose Ethernet frames to the existing Link interface only after successful association and authentication. The current Link implementation supports one registered interface, not concurrent wired/wireless operation or automatic failover.

## 3. SSH service placement

SSH must be implemented as an isolated service rather than an unrestricted command interpreter in kernel context. The current Pacific Terminal is a GUI input demonstration, not a complete command shell.

Candidate implementations examined:

- wolfSSH 1.6.0 with wolfSSL 5.9.6: custom I/O APIs fit embedded systems, but the identified GPLv3/commercial licensing requires a separate project licensing decision before integration.
- Dropbear 2025.89, commit 179de98f7b9584a309ffc48e39c61da940760740: permissively licensed core with bundled LibTomCrypt and LibTomMath. Its existing server depends on POSIX descriptors, select, pipes, fork, process lifecycle, account lookup and terminal/session facilities. It cannot be directly linked as a working YuanxiangOS service.

The preferred permissively licensed route is a Ring 3 Dropbear port with a bounded OS compatibility layer. Preserve upstream authentication, packet validation, key exchange and cryptographic behavior. Do not replace these with unreviewed custom cryptography or fake successful POSIX operations.

## 4. Required SSH prerequisites

- Process-owned TCP endpoints with bounded buffers, validated user pointers, blocking waits, close and exit cleanup.
- A reliable entropy interface and fail-closed key generation; no fixed seeds or shared example host keys.
- Per-device host key provisioning and persistence, plus an explicitly configured authorized public key.
- Nonblocking or scheduler-backed I/O, monotonic timeouts and isolated session lifecycle.
- Initially a restricted command dispatcher with help, version and network status commands. No arbitrary kernel memory access, forwarding, SCP or SFTP.
- Authentication rejection tests, malformed packet tests, connection limits, resource reclamation and interoperability with an actual OpenSSH client.

SSH remains unimplemented and port 22 must stay closed until these prerequisites and tests are complete.

## 5. Ring 3 network ABI progress

The outbound TCP endpoint service and SDK network.h have passed the isolated QEMU integration test using NetworkProbe.gapp. Validated behavior includes connection establishment, payload exchange, scheduler-backed readiness waiting, timeout handling, invalid user-pointer rejection, transactional receive, stale handle rejection and process reaping.

The AMD64 SDK linker now guarantees a nonempty writable PT_LOAD even for applications without global variables. The strict kernel ELF validation rules remain unchanged.

Inbound listening must require explicit kernel authorization for the service process. Pending accepted connections must be bounded, inherit the listener's owner and be reclaimed on listener close or process exit. Port 22 remains closed until the actual SSH service and authentication have passed verification.

### Inbound TCP integration milestone

The authorized Ring 3 NetworkServerProbe has passed the isolated QEMU integration test on port 18082. The test verified TCP handshake, blocking Listen/Accept readiness, continued session communication after closing the listener, exact echo payload, peer EOF and process reaping. The outbound probe also verified that ordinary applications cannot invoke Listen or Accept successfully without explicit kernel authorization.

This milestone establishes a usable transport foundation for SSH, but does not establish SSH encryption, key exchange or authentication. The test listener remains excluded from normal builds.

### Cryptographic implementation milestone

The pinned Dropbear 2025.89 and bundled LibTomCrypt primitives have been compiled for the native AMD64 Ring 3 environment without Linux runtime dependencies. CryptoProbe passed SHA-256, SHA-512, RFC 7748 X25519, RFC 8032 Ed25519, ChaCha20, RFC 8439 Poly1305 and negative signature/message tests in QEMU. The process exited and was reaped successfully.

The hardware RNG syscall also passed bounded-length and invalid-pointer integration tests. These results establish functional cryptographic primitives, not comprehensive cryptographic security certification. SSH transport, transcript hashing, key derivation, authenticated packet handling, rekeying, host key provisioning and public-key authorization remain separate requirements.

### SSH transport integration milestone

The Ring 3 CryptoProbe has passed independent reference tests for SSH exchange hashing, directional key derivation, OpenSSH ChaCha20-Poly1305 framing, authentication failures, replay rejection, directional NEWKEYS transitions and the complete server ECDH reply and host signature. The TCP stream adapter has also compiled successfully.

The next integration gate is an actual Windows OpenSSH client connecting to an isolated QEMU guest using a freshly generated test host identity. The service must reject authentication until explicitly configured public-key authorization is implemented. Test identities must never be reused for deployment. Full rekeying, strict key exchange, persistent host identity provisioning, authorization, graceful session shutdown and adversarial interoperability tests remain outstanding. Native Wi-Fi remains incomplete.

### Real OpenSSH interoperability milestone

Windows OpenSSH_for_Windows_9.5p2 with LibreSSL 3.8.2 successfully connected to the isolated YuanxiangOS QEMU guest on experimental port 2222 via a temporary localhost-only forwarding port. The client negotiated curve25519-sha256, ssh-ed25519 and chacha20-poly1305@openssh.com in both directions, verified the host signature and completed SSH2_MSG_NEWKEYS. The guest decoded an encrypted ssh-userauth service request and returned an explicit authentication-unavailable disconnect. Both client-side and guest-side acceptance markers passed, including process reaping.

This establishes real SSH-2 encrypted transport interoperability. It does not yet establish successful user login or remote command execution. Production host key provisioning, public-key authorization, session channel handling, rekeying and native Wi-Fi remain outstanding.

### Public-key authentication milestone

The YuanxiangOS Ring 3 authentication tests passed with independently generated RFC 4252 Ed25519 signatures. Valid signed requests succeed; unsigned key queries do not authenticate. Wrong usernames, wrong keys, modified signatures, cross-session replay, noncanonical signature scalars, truncated requests and insufficient response buffers are rejected.

The next integration gate is a real OpenSSH public-key login using a freshly generated, explicitly authorized test identity. No client private key may be embedded in the guest application. Production host key persistence and native Wi-Fi remain outstanding.

### Authenticated SSH command milestone

The Windows OpenSSH 9.5p2 client successfully authenticated to YuanxiangOS using an explicitly authorized Ed25519 public key over an encrypted SSH-2 connection. The remote version command returned YuanxiangOS AMD64 0.1 with exit status 0. Session channel establishment, exec request acceptance, exit-status delivery, EOF, channel closure and guest process reaping all passed.

This is the first successful end-to-end authenticated SSH command execution on YuanxiangOS. The current implementation is a development-only, single-session service on port 2222, using a temporary host identity and explicitly provisioned test public key. It is not yet a persistent production SSH daemon. Additional command tests, unauthorized identity rejection, host key persistence, repeated connections, transport hardening and native Wi-Fi remain outstanding.

### SSH authorization and command acceptance results

Real Windows OpenSSH integration tests passed for version, help and netstat with exit status 0, and unsupported commands with exit status 127. Incorrect usernames and unauthorized Ed25519 keys were explicitly rejected after successful encrypted handshakes. The service remains an isolated single-session development probe, not a production daemon.

### SDIO implementation progress

SDIO CMD52/CMD53 argument encoding and R4/R5 response handling passed the QEMU kernel self-test. The non-data SDHCI command execution engine has compiled successfully. Physical SDIO initialization, CMD53 data transfer, ACPI host resources, RTL8723BS firmware, wireless association and authentication are not yet implemented or validated.

The SDHCI command engine has now passed its simulated-register integration tests inside YuanxiangOS under QEMU, including response decoding, busy handling, bounded timeout, timer wraparound and recovery-required behavior. The physical controller remains read-only during hardware diagnostics. SDIO bus enumeration is being implemented separately and must pass its own tests before any real hardware activation.

### SDIO transport and identification milestone

The SDIO bus enumeration, CMD53 byte-mode PIO read/write and CIS manufacturer/device identification tests have passed inside YuanxiangOS under QEMU using simulated register and CIS fixtures. Coverage includes voltage negotiation, RCA assignment, CCCR access, 512-byte transfers, unaligned lengths, buffer boundaries, malformed tuples, timeout and recovery-required behavior. The RTL8723BS identity fixture uses vendor 0x024c and device 0xb723.

These results establish tested SDIO protocol components, not physical wireless connectivity. ACPI controller discovery, physical host initialization, firmware loading, wireless scanning, WPA2 authentication and Ethernet-frame integration remain outstanding. Physical storage controllers must not be reset or written during discovery.

### ACPI table discovery milestone

The ACPI RSDP, RSDT, XSDT, FADT, DSDT and SSDT table discovery module has passed its QEMU kernel self-tests using synthetic ACPI tables. Validation covers table checksums, invalid lengths, unsupported physical addresses, missing tables and legacy DSDT fallback. Existing SDIO enumeration, CMD53 PIO, CIS identification and Ethernet regression tests also remain passing.

The next stage must validate complete physical address spans against firmware memory descriptors and supervisor-only identity mappings before reading real ACPI tables. A valid page mapping alone does not establish that a physical address is safe to read. No AML execution, SDIO controller activation or native Wi-Fi connectivity has yet been validated.

### Legacy BIOS ACPI compatibility finding

Actual QEMU SeaBIOS firmware reports an ACPI 1.0 RSDP with OEM identifier BOCHS and RSDT physical address 0x1FFE232E. The RSDT falls inside the reserved memory range 0x1FFE0000-0x1FFFFFFF (128 KiB, Multiboot type 2), rather than an explicitly designated ACPI reclaimable or NVS region. The current conservative reader correctly rejects this range. All existing ACPI parser, memory protection, SDIO and Ethernet tests remain passing.

Legacy BIOS compatibility requires an explicitly bounded firmware-table reading policy. Do not globally permit type 2 memory, since that also includes MMIO, ROM and other reserved resources. The BOCHS test environment must not be treated as evidence of the physical LattePanda memory layout.

### ACPI resource parsing and fixture isolation

FixedMemory32 resource template parsing passed its positive and malformed-input tests. Actual QEMU SeaBIOS RSDT, FADT and DSDT discovery also passed with the bounded legacy compatibility policy. This policy is now disabled by default and requires ACPI_QEMU_FIXTURE=1 in an isolated build. Default builds retain strict ACPI reclaimable/NVS memory restrictions.

The remaining wireless work includes SDIO function activation, host power and clock initialization, trustworthy ACPI device resource resolution, RTL8723BS firmware and register interfaces, wireless association and authentication. Resource parsing alone does not authorize physical controller access.

### SDHCI host initialization milestone

The simulated SDHCI host initialization tests passed in QEMU, covering software reset, 3.3 V power control, initialization clock division, clock stability timeout and unsupported controller rejection. SDIO function activation and previous protocol tests remain passing.

The next implementation step is a bounded MMIO adapter with validated register ranges and a real monotonic timing source. Preparing the adapter must not activate a controller. Physical initialization remains prohibited until the SDIO-only controller identity, ownership, firmware resources and supported power configuration are established. Native Wi-Fi remains unverified.

### SDHCI MMIO validation milestone

The AMD64 MMIO mapping guard and SDHCI register access adapter have passed their QEMU integration tests. The guard checks supervisor access, identity mapping, writable permissions, PCD/PWT flags, register alignment and access bounds. Synthetic addresses were not dereferenced. These checks do not establish physical device ownership or effective cache type.

Native RTL8723BS implementation remains dependent on obtaining the chipset reference driver, firmware and trustworthy platform resource information. The attempted upstream Linux v6.12 lookup timed out. Until these dependencies are available, physical controller activation remains disabled. Independent SSH service lifecycle development can proceed using the already validated Ethernet stack.

### Consecutive SSH session acceptance

The SSHMultiSessionProbe passed real Windows OpenSSH interoperability testing across three consecutive connections within one YuanxiangOS boot. The first authorized connection executed version successfully, the second unauthorized connection was rejected, and the third authorized connection executed help successfully. Strict host-key checking confirmed an unchanged Ed25519 host identity across all three connections. Session cleanup and final process reaping passed.

This validates sequential connection handling and recovery after authentication rejection. Host identity persistence across reboot, production service startup, interactive shell support and native Wi-Fi remain outstanding.

### Deployment prerequisites and current dependency limitations

YuanxiangOS currently exposes a read-only embedded filesystem. BootModules imports trusted .gapp applications into the public /Applications directory. Consequently, this filesystem cannot provide writable persistent SSH host-key storage, and private host keys must not be published as ordinary application files or embedded in a distributable ISO.

The next SSH milestone is a dedicated service configuration interface with process-scoped access, explicit listener authorization, bounded session handling and fail-closed startup when configuration is absent. Persistent host identity across reboots requires a separate trusted provisioning mechanism; an in-memory key is stable only during the current service lifetime.

The Windows HTTPS request for Linux v6.12 RTL8723BS reference source returned HTTP 429 Too Many Requests. The earlier WSL request timed out. Neither attempt obtained driver source. Further automatic requests to the same endpoint are suspended. Native Wi-Fi remains incomplete pending reference source, firmware and verified platform resources. Ethernet and SSH development can continue independently.

### Ring 3 SSH configuration acceptance

SSHGetConfiguration syscall 43 passed actual QEMU user-mode integration tests. Unauthorized processes are denied, invalid destination buffers do not consume configuration, authorized delivery succeeds exactly once, repeated requests are rejected, and both test processes are reclaimed successfully. ARP, ICMP and closed-port TCP regression tests also passed.

The configuration interface is ready for integration with the SSH service. Real host-key provisioning, production listener startup and persistent identity storage remain outstanding. Synthetic configuration bytes must never be used for cryptographic operations.

### Listener authorization acceptance

Process and port scoped listener authorization passed QEMU integration tests. NetworkServerProbe rejected ports 22 and 18081 before successfully listening on its authorized port 18082. TCP handshake, bidirectional payload, EOF and process reclamation passed. The OpenSSH consecutive-session regression also passed on port 2222, including unauthorized key rejection and stable host identity. The configuration-driven SSHService application has compiled successfully but has not yet completed runtime acceptance.

### SSH service provisioning requirements

Service startup must be explicitly authorized by trusted kernel code. Missing or malformed configuration must leave all SSH ports closed. Client authorization requires an explicitly configured Ed25519 public key. Host private keys must not be placed in the public application filesystem, kernel command line, source control or distributable ISO.

The initial configuration-driven integration test will use an isolated QEMU instance, a temporary test host identity and localhost-only forwarding. Persistent host identity across reboots requires a separate protected provisioning or storage mechanism. Production configuration must not fall back to deterministic test keys.

### Unprovisioned SSH permission acceptance

The SSHServiceConfigTest passed actual Ring 3 integration testing. An unprovisioned process cannot retrieve SSH configuration or listen on TCP ports 22 and 2222. Process reclamation and Ethernet regression tests passed. This verifies kernel permission enforcement, but does not yet constitute runtime acceptance of SSHService.gapp itself.

### Configuration-driven SSH service integration

The isolated SSH service fixture kernel has compiled successfully. SSHService.gapp receives its configuration through syscall 43 and is explicitly authorized to listen on port 2222. The fixture kernel contains a disposable host identity and must never be distributed or deployed.

Runtime acceptance must pin the independently generated host public key before the first connection, use strict host-key verification for every connection, verify successful and rejected client authentication, and confirm that the service remains alive after subsequent successful sessions. Unlike SSHMultiSessionProbe, SSHService is not expected to exit after three connections. Test shutdown must terminate only the isolated QEMU process.

### Configuration-driven SSH service runtime acceptance

SSHService.gapp has passed its first end-to-end Windows OpenSSH integration test using kernel-provisioned configuration, independently pinned Ed25519 host identity and port-scoped listener authorization. The listener lifecycle defect was corrected by treating SocketWait TimedOut (-110) and WouldBlock (-11) as recoverable conditions rather than terminating the service. The regression test uses three-second intervals between connections and verifies authorized version execution, unauthorized key rejection, subsequent authorized help execution and continued service operation.

This milestone establishes a configuration-driven, sequential SSH command service over the existing Ethernet stack. It remains an experimental deployment because the isolated fixture kernel contains a disposable host identity. Production key storage, trusted provisioning, interactive shell support, service shutdown, longer-duration testing and physical network validation remain outstanding.

### Restricted shell input milestone

The bounded ShellInput parser has passed its startup self-test inside the actual Ring 3 SSHService application. The configuration-driven OpenSSH regression also passed, including strict host identity verification, successful commands, unauthorized key rejection and repeated connections after idle timeouts.

The next stage is integration with SSH session channel requests and channel data, retaining the existing read-only command whitelist. Interactive shell support must respect peer receive windows, maximum packet sizes, input length limits, EOF, channel closure and bounded session deadlines. PTY allocation, arbitrary executable launch, forwarding and filesystem access remain disabled. The existing exec command path must remain compatible.

### Restricted SSH shell interoperability milestone

The first real Windows OpenSSH non-PTY shell integration test passed. One authenticated shell channel successfully processed version, help and exit. Existing exec commands, unauthorized-key rejection, pinned host identity verification and sequential service operation also passed.

The shell uses bounded line input, explicit command dispatch and SSH channel receive-window accounting. Arbitrary executable launch, PTY allocation, forwarding and filesystem access remain disabled. Output exceeding available peer window or packet limits currently terminates the session rather than buffering indefinitely. Full flow-control interoperability, production provisioning and native wireless hardware support remain outstanding.

### Restricted shell input acceptance

Real Windows OpenSSH testing confirmed rejection of 129-byte command lines, invalid ESC control characters and unsupported commands. Backspace handling, CRLF normalization and recovery to valid commands passed within the same authenticated shell session. Existing exec functionality, strict host identity verification and unauthorized public-key rejection remain passing.

### SSH fixture packaging isolation acceptance

The linked experimental kernel contains GRAPHOS_TEST_ONLY_SSH_PRIVATE_KEY_V1. Default ISO packaging rejects marked kernels, explicit fixture packaging rejects destinations outside the isolated build directory, and ordinary kernels cannot be packaged using the fixture override. All rejection tests passed without producing an ISO. Ordinary kernel packaging and QEMU network regression also passed. Explicitly authorized fixture packaging successfully completed the OpenSSH restricted-shell regression.

This guard prevents accidental packaging through the current SDK tool. It does not encrypt private keys or identify older unmarked experimental images. Existing experimental artifacts must remain local and must not be distributed.


### SSH 服务生命周期与连续会话耐久测试（2026-12-21）

普通 lwIP 实验内核已接入独立的 SSHService::poll() 生命周期维护，不再依赖网络测试夹具。测试夹具构建继续使用原有轮询路径，避免重复维护。默认不自动启动 SSH，不提供默认凭据。

本轮实际 QEMU + Windows OpenSSH 验收结果：

- 普通 lwIP 内核与独立 SSH fixture 内核编译成功。
- 服务启动、重复启动拒绝、停止、进程回收及重新启动测试通过。
- SSH Shell 输入边界及异常会话回归通过。
- 未配置进程无法获取 SSH 配置，无法监听 22 或 2222 端口。
- 测试密钥镜像发布隔离检查通过。
- 新增 test_ssh_service.py 的 --extra-sessions 和 --idle-seconds 参数，默认保留原有测试行为。
- 单次 QEMU 启动完成 113 次 SSH 连接尝试，其中 102 次合法公钥认证成功、11 次非法密钥正确拒绝。
- 最后一次合法连接前保持 60 秒空闲，恢复连接成功。
- 所有连接执行严格主机身份验证，合法命令返回符合预期，会话完成计数正确。
- 耐久测试总耗时 146.8 秒，退出码 0。

该结果证明了实验 SSH 服务的连续会话处理能力，但不等同于无限期稳定性、并发会话支持或完整内存泄漏检测。当前 FS 为只读接口，正式主机密钥持久化仍依赖可写存储及安全配置机制。VirtualBox、LattePanda 真机及 RTL8723BS 无线联网尚未完成验收。

补充生命周期回归：新增 Sockets::active_count(owner) 内核诊断接口，统计指定 PID 所有未释放的 Socket 槽位，包括待接受连接。SSH 服务停止测试现在显式检查旧 PID 的 Socket 数量为零、监听端口失效及进程已回收。重新编译实验内核并执行真实 OpenSSH 回归，退出码 0，耗时 18.4 秒，全部断言通过。该检查不改变 SDK 或用户态 Syscall ABI。


### VirtualBox 7.2.8 实际网络与 SSH 验收（2026-12-21）

- 专用虚拟机：YuanxiangOS-SSH-Fixture，512MiB RAM，单核，Legacy BIOS，VBoxVGA。
- 网卡：Intel 82540EM，PCI ID 8086:100E，NAT 模式。
- 客户机 IPv4：10.0.2.15/24，宿主机回环端口 57703 转发至客户机 2222。
- E1000 初始化时链路暂时为 down，随后自动恢复为 up，无需修改驱动。
- AMD64 内核、内存管理、Ring 3、ACPI 固件表读取及 GUI 初始化通过。
- SSH 服务启动、重复启动拒绝、停止、资源回收和重新启动通过。
- Windows OpenSSH 9.5p2 实际加密握手通过，协商 Curve25519-SHA256、Ed25519、ChaCha20-Poly1305。
- 严格主机公钥验证通过。
- 合法公钥认证成功，非法公钥返回 Permission denied (publickey)，退出码255，随后合法连接恢复正常。
- version、help、netstat 三条远程命令全部通过，退出码0。
- netstat 返回 IPv4: 10.0.2.15、Gateway: 0.0.0.0、Link: up。
- 新增 prepare_vbox_ssh_fixture.py，用于独立打包 VirtualBox SSH 实验镜像。

结论：VirtualBox 环境下 E1000 有线网络、静态 IPv4、TCP、SSH 公钥认证及远程命令已通过端到端验收。当前测试未覆盖 VirtualBox DHCP、互联网访问、物理网卡、正式密钥持久化及原生 Wi-Fi。实验镜像不得发布或部署。


## YuanxiangOS Terminal and interactive SSH (2026-12-21)

### Architecture

The Pacific desktop Terminal and SSH interactive shell share the YuanxiangOS Shell (gsh) command core, session state, command editor and path normalization modules. Both execute in Ring 3. Existing SSH exec and non-PTY shell behavior remains compatible with previous clients.

### Interactive terminal

- SSH pty-req and window-change requests are supported with bounded terminal dimensions.
- Missing initial terminal dimensions use an 80x24 fallback.
- Welcome banner, yuanxiangos> prompt, character echo, cursor movement, backspace, command history, Tab completion, Ctrl+C, Ctrl+D and Ctrl+L are implemented.
- Interactive sessions use a 30000-tick inactivity deadline and a 65536 incoming packet limit.
- Output uses an 8192-byte bounded FIFO, respects remote channel credit and negotiated packet size, resumes sending on WINDOW_ADJUST, and drains pending output before normal session closure.
- Output queue overflow or transport failure terminates the session rather than silently discarding output. Full asynchronous backpressure for arbitrarily large input batches is not yet supported.

### Commands

help, version, netstat, uptime, clear, exit, ls, cd, pwd, cat, ps and free.

The interactive shell supports read-only filesystem operations and bounded system information queries. It does not support arbitrary executable launch, forwarding, SFTP, shell scripting or a full POSIX PTY device.

### Runtime validation

- QEMU and Windows OpenSSH: all 12 commands, directory navigation, file reading, history, completion, backspace, clear and normal exit passed.
- VirtualBox 7.2.8: interactive SSH session, network status, memory and process queries, directory operations and normal exit passed.
- Pacific desktop Terminal: QEMU and VirtualBox launch, rendering, keyboard input, exit and memory reclamation passed.
- Latest output adapter regression: QEMU SSH interaction passed in 10.3 seconds.
- Terminal FIFO and mocked transport tests passed, covering zero credit, partial credit, window recovery, FIFO order, packet limits, CRLF and transport failure.
- Real OpenSSH endurance test: 100 version commands in one authenticated PTY session, 20-second idle recovery, subsequent netstat and clean exit passed in 42.4 seconds. Captured output was 15950 bytes.
- Ring 3 system query validation and existing ABI regression passed twice during QEMU startup, including invalid pointers, structure sizes, directory indexes and file read boundaries.

The small-window recovery test uses a mocked transport. Actual encrypted SSH zero-window recovery and arbitrary sustained output backpressure have not yet been independently verified. Paramiko was unavailable in both Windows and WSL, so no additional dependencies were installed.

Ordinary AMD64 and hybrid ISOs include Terminal.gapp without experimental SSH credentials. SSH fixture images remain disposable, isolated test artifacts and must not be distributed or deployed.


## Default AMD64 networking

The standard AMD64 kernel now enables lwIP 2.2.1, E1000 and the native Socket API by default. The Windows build.bat grubiso command builds the network-enabled hybrid ISO at build/x86_64/yuanxiangos-hybrid.iso without requiring additional arguments.

When no explicit IPv4 configuration is provided, the kernel starts DHCP automatically. Explicit static IPv4 configuration remains supported. Invalid or conflicting explicit configuration does not trigger automatic DHCP. Systems without a supported network adapter continue to boot normally. The current network stack requires hardware randomness; no predictable random-number fallback is introduced.

The default build explicitly disables experimental TCP listeners, network probes and SSH fixtures. The standard ISO excludes SSHService.gapp and disposable SSH credentials, and includes the lwIP license. SSH provisioning remains independent of automatic network initialization.

QEMU and VirtualBox NAT tests confirmed automatic DHCP configuration without modified GRUB arguments. The isolated Ring 3 TCP regression also confirmed outbound connections, payload echo, endpoint closure, timeout handling, transactional user-memory copies and stale-handle rejection.


## Integrated SSH deployment

The standard AMD64 BIOS and hybrid ISO builds now include SSHService.gapp and the applicable cryptographic licenses. Standard images contain no deployment credentials and do not start an SSH listener. This supersedes the earlier requirement to exclude SSHService.gapp entirely from standard images.

Explicit private deployments use sdk/build/provision_ssh.py to generate an independent Ed25519 host identity and authorize a client public key. The private boot configuration module is excluded from the public guest filesystem. The kernel retains the deployment configuration for service restart and uses the existing one-shot PID-bound credential delivery mechanism for each SSH service process.

The service manager starts the provisioned service asynchronously after DHCP and link readiness. Local Terminal management uses additive syscall IDs 49 and 50, with kernel-established GUI application identity checks. Remote shell commands cannot start or stop the SSH service. Runtime enable/disable settings are not persistent across reboot.

QEMU and VirtualBox deployment tests confirmed automatic startup, strict host identity verification, authorized public-key authentication, unauthorized key rejection, PTY interaction and local service restart. Direct unauthorized Ring 3 management and credential retrieval attempts were rejected.

Private deployment images contain unencrypted host key material and are restricted to controlled local development. Host filesystem access controls remain essential. See docs/YUANXIANGOS_SSH_DEPLOYMENT.md for provisioning, build commands, NAT forwarding and connection instructions.
