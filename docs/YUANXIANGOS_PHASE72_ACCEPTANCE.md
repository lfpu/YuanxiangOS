# YuanxiangOS Phase 7.2 HTTP专项验收记录

## 当前验收状态

Phase 7.2独立Ring3 HTTP服务、有界协议解析、监听授权、资源生命周期、正式构建集成及宿主和QEMU验收已完成。默认关闭HTTP监听，不开放远程管理接口。真实硬件验收及TLS管理能力不属于本阶段已完成范围。

## 实现及安全边界

- HTTPService.gapp为独立静态AMD64 ELF64 ET_EXEC，入口0x8000000000，无未解析符号，不注册GUI应用，不授予服务管理能力。
- 固定8080端口；仅显式yuanxiangos.http=on允许启动。默认关闭、重复及冲突配置均拒绝监听。
- 请求头总容量2048字节、单行256字节、最多24个Header、路径128字节；响应缓冲区512字节。
- 支持受限HTTP/1.0及HTTP/1.1、GET和HEAD，仅提供/和/health静态公开内容。管理路径返回404；不支持请求体、Transfer-Encoding、Keep-Alive、流水线处理或协议升级。
- 单个活动请求；请求头绝对期限300 ticks，响应发送及完成确认各200 ticks。超时和失败执行有界资源回收。
- AMD64新增SocketFinish syscall 66，确认发送队列清空后转移PCB所有权给lwIP；保留原SocketClose强制关闭语义。
- 双监听授权容量2，每个所有者仅有一个固定监听端口，不允许不同所有者共享端口。SSH与HTTP独立授权及回收。
- HTTP注册为第六类服务，依赖Network服务。授权控制不得覆盖启动时的禁用策略。

## 实际问题及修复

1. Windows宿主在无监听场景返回WinError 10053。仅在禁用场景允许无响应字节的TCP中止；正常HTTP请求仍要求完整响应及连接关闭。
2. HTTP首次停止后重启失败，状态Failed、PID=0。区分退出码后确认是监听失败111而非ELF创建失败102。结合实际lwIP tcp_bind及TIME_WAIT检查机制，启用仅限可信监听路径的SO_REUSEADDR，同时保留独占活跃监听检查及lwIP协议资源所有权。失败绑定及出站连接清除监听专用复用标志。
3. 修复后BIOS、UEFI x64、UEFI IA32三种环境均通过独立HTTP/SSH停止重启验收。

## 已通过测试

- 最终综合宿主回归10个Make目标全部通过。
- HTTP最终QEMU矩阵18/18：BIOS E1000、UEFI x64 VirtIO-net、UEFI IA32 E1000，各覆盖Desktop/Headless与enabled/default-off/conflict三种策略。
- 六组启用场景分别执行32次额外健康检查，共192次连续连接回归；另验证分片、GET/HEAD、400/405/408/431/505错误响应及管理路径404。
- 最终HTTP/SSH双服务共存矩阵3/3，累计9次HTTP停止重启及3次SSH停止重启，验证另一服务PID保持、原SSH主机身份、远程管理拒绝及本地操作审计。
- BIOS Headless双服务环境SSH持续运行60秒通过，四次内存采样均为Total=524160、Free=502984、Allocated=9752、Reserved=11424 KiB，进程清单稳定。
- 无lwIP配置独立编译链接通过，正常HTTP隔离内核及无lwIP内核nm -u均无输出。
- Phase 7.1正式ISO、正式内核、Terminal.gapp和ShellWorker.gapp四项SHA256保持不变。

## 最终专项镜像SHA256

路径均相对于build/phase72-http/。

| 镜像 | SHA256 |
|---|---|
| desktop/conflict/yuanxiangos.iso | 307E12EFB014C5A497FA07DA1D39379B9C6D4F67222694D0433EEE2CBDFE51FB |
| desktop/default-off/yuanxiangos.iso | 7494FC543ABF046A86E05702AF3179C59263A82D5EC1559181F571A595C3C546 |
| desktop/enabled/yuanxiangos.iso | 7D3CF83C9919FE41EC02A6C44359A6E7F99D2E6E2DE4824E3B75A13535EDC93A |
| headless/conflict/yuanxiangos.iso | 0AE03C097FA7CDA1A30391A875181EAC59F60875CC0CA7E18BBEB031DE900C67 |
| headless/default-off/yuanxiangos.iso | F0F4CF8FCC4D33FCBF2445A5BE759789986FA8DFE81A706D7C935B079CD7E8EA |
| headless/enabled/yuanxiangos.iso | 3D73C592B1735E7A262A0196F977186A333CBCB1DE9EE726413F712FE27852E7 |

## 后续阶段及限制

- 尚未提供TLS、Web身份会话、角色授权、远程管理API或速率限制；这些属于Phase 7.3。
- 真实硬件尚未验收；不得将宿主和QEMU结果扩大为真实硬件支持结论。

### SocketAccept兼容性修复及正式构建进展

- 最新SocketWait专项发现真实NetworkProbe退出码0x17（十进制23），原因是未授权调用SocketAccept时提前执行监听状态验证，破坏原有PermissionDenied返回约定。通过ListenerAuthority::has_owner恢复授权优先检查顺序，仍保留监听状态及端口授权校验。
- 未修改原NetworkProbe验收条件。修复后listener-authority-test通过，BIOS Desktop/Headless分别搭配E1000及现代VirtIO-net的真实SocketWait矩阵4/4通过，四组NetworkProbe均exit=0、fault=0，累计128轮生命周期验收。
- 最新修复内核重新构建HTTP隔离镜像后，BIOS E1000、UEFI x64 VirtIO-net及UEFI IA32 E1000的HTTP矩阵18/18通过；HTTP/SSH独立监听及停止重启矩阵3/3通过。累计9次HTTP重启及3次SSH重启，另一服务PID、SSH主机身份和管理授权隔离保持正确。
- 前文60秒持续运行记录属于SocketAccept修复前的验收结果，不将其表述为最新内核的持续运行测试。
- Phase 7.1四项受保护产物升级前SHA256全部一致，已经归档至build/phase72-baselines/phase71-release，并逐项核对归档哈希，附sha256.json。
- 正式构建入口已集成HTTPService，build.bat grubiso成功生成59572224字节混合启动ISO，包含Legacy BIOS、UEFI x64及UEFI IA32启动支持。正式镜像直接运行验收已通过，具体结果见下方最终验收记录。

### Phase 7.2正式构建产物SHA256

| 文件 | SHA256 |
|---|---|
| build/x86_64/yuanxiangos-hybrid.iso | C2378AE396779A1944489D9900EE1876EAA38FB1B361D4E4F93642E6395608E5 |
| build/x86_64/kernel.bin | 0802F6936A841E55DD0649D653E65E7E35C074CBF3415CFDA04293B11A3F686E |
| build/applications/x86_64/Terminal.gapp | 0F7383EF332A1D378EFEB558DA1262FB715D1F3A984929889EB37BFEC5BBE6F9 |
| build/applications/x86_64/ShellWorker.gapp | C0B94222F6523F547F91BD8C949ACD10C0679A141DE43DBFAB27C8E069F3B6C3 |
| build/applications/x86_64/HTTPService.gapp | 764067C444C0AA59A026BDBADBD25F4B3605C04CD7A132569AC5BCE95B03FDC3 |

## 最终正式配置验收

- 普通运行验收构建入口已同步纳入HTTPService.gapp，Desktop及Headless镜像均包含8个标准应用，与正式发布配置一致。
- 新增test_http_service_qemu.py的--release-iso参数，直接使用未经修改的正式混合ISO验证默认Desktop启动策略，不重新打包正式产物，不修改启动授权。
- 正式ISO直接HTTP默认关闭验收3/3通过：BIOS E1000、UEFI x64现代VirtIO-net及UEFI IA32 E1000。每组主动发起3次HTTP连接，均无HTTP响应及监听成功标记，测试期间虚拟机正常运行。
- 最终八应用正常运行矩阵12/12通过：BIOS、UEFI x64、UEFI IA32各4组，覆盖Desktop/Headless、有网与无网；UEFI x64使用现代VirtIO-net。测试耗时分别59.3、70.7、73.1秒。
- 最终宿主综合回归9/9通过，耗时5.9秒，包含HTTP parser、response、boot policy、listener authority、server client、server snapshot、service registry、service audit及WaitRegistry。WaitRegistry内部6/6通过。
- SocketAccept修复后的正式八应用配置SSH持续运行测试Desktop及Headless 2/2通过。Headless四次采样均为Total=524160、Free=503052、Allocated=9684、Reserved=11424 KiB，进程清单稳定，已有SSH认证及远程管理拒绝行为保持有效。
- 最终测试结束后，正式ISO、kernel.bin、Terminal.gapp、ShellWorker.gapp及HTTPService.gapp五项SHA256与上述正式构建记录完全一致。
- 历史构建清理已删除88份可重建测试ISO及56个Python缓存文件，释放4373.41MiB历史ISO逻辑空间，保留全部测试源码、日志、关键基线和正式产物。清理后正式五项及Phase7.1归档四项哈希均通过，listener-authority-test再次通过。删除清单位于build/phase72-baselines/retired-runtime-isos.json。历史专项需要复验时应通过对应构建入口重新生成镜像。

## 阶段结论

Phase 7.2完成。HTTP仅提供明确启用后的公开静态服务，不提供管理API，不允许明文HTTP承载远程管理凭据。后续Phase 7.3必须先建立TLS、身份会话、角色授权、请求速率限制及审计安全边界，再开放经过授权的Web管理操作。生产BSP调度及既有设备安全策略保持不变。上述结果仅覆盖宿主及已执行的QEMU验收，不代表真实硬件或完整历史故障矩阵已重新通过。
