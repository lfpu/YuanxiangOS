# YuanxiangOS Phase 7.3 Web管理安全基础设施

状态：实施中，尚未开放Web管理监听。

## TLS依赖及资源边界

- 本地存在wolfSSL 5.9.6，源码提交e45c9bb894c69176b7c1b8c45aa04fbe258a3370。其GPLv3或商业授权要求尚需解决，当前仅允许独立移植实验，不纳入正式发行。
- AMD64用户进程最大拥有256页，用户栈4页（16KiB）。TLS实现必须使用有界内存分配并验证实际ELF装载页数、栈预算和资源回收。
- 已核对TLS1.3服务端、证书内存加载、自定义网络回调及内存分配接口。随机源计划复用GetRandom syscall 42，失败时关闭连接，不允许可预测回退。
- 现有ClockSource仅提供单调时间，不能用于X.509证书有效期检查。禁止关闭证书有效期验证。

## UTC及RTC基础设施

- 已实现UTC日历转换、BCD及二进制RTC格式解析、FADT世纪寄存器元数据校验、有界双快照读取、CMOS访问授权及选择器恢复事务。
- 独立宿主专项均已通过。实际硬件访问、CMOS/NMI端口所有权、可信UTC来源及时间回退检测仍未验收。
- RTC有效日期不等同于可信UTC。没有明确的UTC授权及可靠时间来源时，Web管理服务必须保持禁用。
- 当前没有扩大用户进程管理权限，没有修改既有HTTP公开服务或SSH认证策略。

## 下一步

先进行独立TLS库freestanding编译和资源预算验证，随后完成可信时间、私有证书部署、Ring3 TLS传输、身份授权及有界Web管理协议。保持正式Phase 7.2产物不变。

## wolfSSL freestanding TLS 移植阶段验收

- 独立构建入口：`apps/web_management/tls/Makefile`，使用 `make all protocol`，产物隔离在 `build/phase73-tls/`。
- 已完成密码学、ASN.1、TLS协议层、TLS 1.3、密钥派生以及平台适配模块编译。SP数学实际字长为32位，因此使用纯C的sp_c32后端，确认导出10个P-256相关函数。
- 全部实验对象执行 `ld -r` 部分链接，`nm -u` 未解析符号为0。未使用宿主socket、glibc私有字符接口或宿主时间函数解决链接依赖。
- 字符串运行库专项通过，确认调用6个独立重命名的实际实现，覆盖截断、填充、无符号字符比较、零长度及ASCII字符分类边界。
- 时间适配和真实wolfSSL ASN.1日期验证专项通过。无可信UTC时拒绝日期验证；负时间、时区偏移及越界时间不会进入无界日历转换循环。显式测试时间仅用于宿主验证，不作为运行时可信UTC来源。
- GCC栈使用报告中最大单函数栈消耗为448字节，尚未完成完整调用链和Ring3栈水位验收。
- 当前仅完成独立编译、符号闭合及上述宿主专项。真实TLS握手、随机数质量、可信UTC授权、证书配置、内存峰值及网络生命周期仍待验证。不得据此启用正式Web管理监听。

### TLS上下文及会话生命周期宿主验收

- 使用独立生成的P-256/SHA-256测试证书及私钥，DER缓冲区加载与私钥匹配检查均成功。测试凭据仅位于build/phase73-tls/fixtures，不得进入正式镜像。
- 无服务器凭据100轮全部拒绝，仅加载证书而缺少私钥时拒绝会话创建。
- 完整凭据下TLS会话对象创建及释放100/100成功。
- 对成功会话创建路径的5个实际分配点分别注入持续内存分配失败，5/5拒绝，5/5恢复；每轮堆使用量均回归对应基线。
- 使用YuanxiangOS真实256KiB BoundedHeap，通过wolfSSL分配器回调进行宿主测试；实测堆峰值6080字节，最终剩余0字节。
- 本专项未触发随机数回调（random_calls=0），因此只证明上下文、凭据加载、会话对象和指定分配失败路径的生命周期行为，不证明随机数质量、握手成功或网络安全。可信UTC及正式Web管理监听仍未启用。

### RNG失败传播专项

- 真实wolfCrypt RNG接口执行32轮初始化、随机块请求及释放，32/32触发失败熵源，32/32正确返回错误，输出缓冲区全部清零。
- 同批回归完整凭据会话100/100、分配故障拒绝5/5、恢复5/5通过，堆峰值6080字节，最终剩余0字节。
- 当前结果仅覆盖宿主注入的熵源失败路径，尚不能证明YuanxiangOS实际随机数系统调用的成功路径、硬件熵源质量或TLS握手行为。

## 实际Ring3 TLS运行时专项

- TLSProbe.gapp完成独立ELF64静态链接，未解析符号为0，RX与RW加载段权限分离。映像71页，加用户栈4页合计75页，未扩大现有256页进程资源预算。
- BIOS QEMU TCG单CPU、512MiB、无虚拟网卡矩阵4/4通过：Desktop/Headless分别启用及禁用RDRAND。
- 每个场景执行32轮777字节wolfCrypt RNG请求及32轮TLS上下文生命周期测试。RDRAND可用时请求成功；不可用时正确返回失败并清零输出。无服务器凭据时拒绝会话创建。
- 四个场景均正常退出，exit=0、fault=0，进程成功回收且注册表记录移除。Headless调度33次，Desktop调度34次。
- ISO打包授权拒绝专项8/8通过。实验镜像仅包含TLSProbe.gapp，不包含测试私钥或证书，不授予网络监听能力。
- 正式混合ISO、正式内核、Terminal及ShellWorker的SHA-256与Phase7.2验收记录一致。

| 实验产物 | SHA-256 |
|---|---|
| desktop.iso | B4BA4BF17D57AB5B23D8D104133E5B20FF72683C7C0232E7A3C84F27EC5CB54D |
| headless.iso | B16AFA69B82DA668FB27F5E7A23FD5C532E319D2F6BB1150FE9A32EDBEC5CD11 |
| TLSProbe.gapp | A9A402A5867BF03C2C3A0220526D9CA882668E4A7E8B084E4A8E812DBF525298 |
| kernel/kernel.bin | 936497CE06771F91EF465B7E79D59AED93549F5CDCE4C3B7F0C9D95EB0E92E91 |

以上产物均位于build/phase73-tls。QEMU模拟RDRAND成功不代表物理CPU熵源质量已经验证。真实TLS握手、可信UTC接入、正式服务授权、身份会话及审计仍需继续完成。

### 可复现构建回归基线（替代前述实验产物哈希）

`make -C apps/web_management/tls probe` 已固化显式对象清单、部分链接及Ring3静态链接规则。重新构建和打包后，BIOS QEMU Desktop/Headless、RDRAND可用/不可用矩阵再次通过4/4。

| 最新实验产物 | SHA-256 |
|---|---|
| desktop.iso | 28DFA8527A8849629C3224722C2ECDCE683FFCFD57E6D28CA7E76125D60317F9 |
| headless.iso | C2F1B118F8BD8FA5C75644D537042DE40472D611BFCC3D7FBC0DBBBCA923B2CB |
| TLSProbe.gapp | 5DB665F15C16DF181AC7947838CCF95554E0C9E159BC865AFDB9E722D949672C |

实验内核未重新构建。当前继续推进Web身份会话、访问控制及审计模块，Phase7.3尚未完成。

## Web身份会话与访问限制基础设施

- 登录准入策略LoginRateLimit宿主专项6/6通过：每来源每60秒最多5次，全局固定窗口最多20次，32个来源记录。活跃记录不被驱逐，容量不足拒绝新来源，单调时钟回退后关闭准入。
- 固定窗口策略允许跨窗口边界的短时突发，不等同于滑动窗口，也不能独立防御网络层拒绝服务。
- 正在实现独立SessionTable：最多8个活跃会话，256位随机令牌，5分钟空闲超时、30分钟绝对有效期，支持主动撤销及身份撤销。当前尚待专项测试。
- 会话身份与内核进程能力严格分离。会话模块不得自行授予ServiceInspect或ServiceControl；实际身份认证、授权检查、TLS传输绑定和HTTP请求安全检查仍需接入并验收。

### Web会话表宿主验收

- SessionTable专项8/8通过，覆盖256位令牌逐字节篡改、身份绑定、注销、空闲超时、绝对有效期、容量耗尽、熵源失败、全零令牌、重复令牌、身份撤销及时间回退。
- 最大8个活跃会话，不驱逐有效会话。令牌比较遍历全部32字节，撤销时清零内部令牌。
- 当前仅验证会话存储与生命周期。真实身份认证、令牌传输安全、HTTP请求授权和内核管理能力接入仍未完成。

### Web凭据验证宿主验收

- 使用wolfCrypt原始PBKDF2-HMAC-SHA256实现，600000次迭代、32字节盐、32字节验证值，不保存明文密码，不允许降低迭代次数或默认凭据回退。
- 独立Python hashlib参考向量验证通过，错误密码、非法输入及凭据配置、内存分配失败与恢复专项全部通过5/5。
- 宿主单次正确密码验证CPU耗时1031.29ms，真实BoundedHeap峰值624字节，最终剩余0字节。
- 约1秒的宿主CPU耗时表明认证计算必须与普通HTTP处理隔离，限制同时执行的密码验证数量，并保持调度可抢占。Atom x5-Z8350实际耗时及后台服务响应影响尚未验收。
- 此阶段只验证密码派生及比较，不代表远程身份认证、会话签发或管理授权已经完成。

### 认证协调器及真实密码验证集成

- AuthPolicy宿主专项8/8通过，覆盖安全传输门控、可信UTC门控、先限流后密码验证、身份绑定、注销、凭据替换及熵源失败。
- 统一单调时钟门控覆盖登录、会话验证及注销操作。发现时间回退时撤销会话、清除凭据并锁存故障，禁止重新配置绕过保护。
- 真实wolfCrypt PBKDF2与认证协调器集成测试6/6通过，错误密码及分配失败均不能签发令牌，正确密码能够建立有效会话，注销后立即失效。
- 最新宿主单次密码验证CPU耗时1031.43ms，堆峰值624字节，最终剩余0字节。
- 集成测试中的安全传输状态、可信UTC及令牌随机数属于宿主测试夹具，不能作为真实TLS连接、正式身份授权或硬件时间来源的验收证据。

### Web认证审计集成

- AuthAudit独立专项6/6通过，固定64条记录容量，保持事件序列并明确统计覆盖数量。
- AuthPolicy最新专项10/10通过，登录、会话验证及注销结果均纳入审计，覆盖拒绝、限流、资源失败及时间回退。
- 失败事件不记录已认证身份，不保存密码、会话令牌、Cookie或HTTP正文。会话验证及注销的来源字段暂为0，待实际传输层提供来源信息。
- 当前审计属于服务本地内存记录，不等同于持久化、防篡改或内核级审计。配置变更和停用事件仍待接入。

- 最新AuthPolicy专项12/12通过，新增显式配置变更及停用审计、凭据替换撤销、非法配置拒绝、管理操作时钟回退检查。审计写入失败锁存故障，禁止重新配置绕过保护。
- 内部安全清理与外部审计操作分离，避免故障关闭时递归记录。外部配置接口仍须由可信管理调用方授权，不得直接暴露为HTTP接口。

### Web管理HTTP请求解析

- 独立RequestParser完成freestanding编译，未解析符号为0，宿主专项6/6通过。
- 支持HTTP/1.1的GET /、GET /api/status、POST /api/login及POST /api/logout。限制头部2048字节、单行256字节、24个头字段及128字节登录正文。
- 验证所有双分片边界、二进制密码正文、长度溢出、重复认证头、重复Content-Length、Transfer-Encoding、流水线请求及缺失Host等情况。
- 使用256位Bearer令牌，不接受Cookie或URL参数认证。暂不提供服务控制路由。解析器成功不代表认证或管理授权成功。

### Web管理请求分发与授权边界

- RequestDispatcher宿主专项8/8通过，覆盖安全传输、可信UTC、非法请求、错误密码、未认证状态查询、独立状态授权、注销及未知路由拒绝。
- 所有请求统一观察安全状态，包括公共Index路由和进入认证前即被拒绝的请求。可信UTC丢失时撤销已有会话，单调时钟回退时锁存故障并禁止重新配置。
- 有效Web会话不等同于内核管理能力。状态查询仍要求独立授权，当前测试使用宿主状态提供者夹具，尚未接入真实Server Manager。

### Web响应及ServerSnapshot编码验收

- HTTP响应编码器宿主专项6/6通过，覆盖准确Content-Length、安全响应头、令牌编码、缓冲区清理及容量边界。
- ServerSnapshot JSON编码器宿主专项6/6通过，freestanding编译未解析符号为0。拒绝非法内存统计、重复服务标识、非法服务状态及JSON注入。
- 最大服务数量测试样本的JSON正文为912字节，完整HTTP响应为1210字节，处于当前4096字节正文及4608字节响应容量之内。
- 状态响应仅包含内存统计、进程数量、网络连接状态及服务摘要，不输出PID、网络地址或凭据。真实Server Manager授权及TLS传输仍待接入。

### Server Manager只读状态桥接

- StatusProvider宿主专项6/6通过。身份授权先于任何SDK状态查询，底层权限拒绝不能通过有效Web会话绕过，失败时清空响应。
- 复用真实collect_snapshot逻辑，ServerSnapshot结构实测752字节；encode_status单函数静态栈消耗160字节。
- 当前SDK传输及身份授权仍由宿主夹具提供。尚未为Web应用新增内核管理能力。
- 下一阶段统一请求处理入口使用服务实例内固定缓冲区，避免将4096字节正文和4608字节HTTP响应同时压入16KiB用户栈。仍需完整调用链及实际Ring3栈水位验收。

### Web管理请求处理链验收

- RequestHandler宿主集成专项5/5通过，连接真实HTTP解析器、认证协调器、会话表、状态采集和响应编码。
- 不安全传输不产生响应或触发认证；错误请求不泄漏之前签发的令牌；状态查询执行独立授权；注销后立即拒绝旧令牌；可信UTC丢失时即使收到非法请求也撤销会话。
- RequestHandler实例实测8800字节，后续必须放置于服务持久存储区或有界堆，不得直接放入16KiB用户栈。
- 本专项仍使用宿主认证、随机数及传输夹具，尚未完成真实TLS握手和网络服务生命周期验收。

### TLS非阻塞传输适配

- IoAdapter宿主专项6/6通过，覆盖4096字节单次传输限制、部分读写、WouldBlock、EOF、连接复位、超时、非法返回长度及参数检查。
- 每次I/O回调最多执行一次底层操作，不内部阻塞或重试。SocketIo采用借用句柄语义，连接驱动负责关闭及资源回收。
- 新增绝对操作期限基础设施，重试不延长期限。后续继续实现握手、收发及关闭驱动并进行真实TLS1.3互操作验收。当前尚未完成握手，正式Web监听保持禁用。

- Deadline宿主专项4/4通过，覆盖正常期限、精确到期边界、32位tick回绕、非法持续时间和向后时间观测。
- WaitPolicy宿主专项6/6通过，覆盖读写就绪、固定期限、FIN后的剩余数据读取、超时、异常事件及非法参数。
- 已确认wolfSSL握手完成、协议版本、密码套件查询及shutdown接口实际存在于当前实验构建。下一步实现有界TLS连接状态机及真实握手互操作专项，尚不启用正式Web管理监听。

### TLS关闭安全边界源码核查

- wolfSSL 5.9.6的shutdown接收路径可能将SOCKET_ERROR_E转换为WOLFSSL_SUCCESS，不能单独作为双向TLS正常关闭的证明。
- wolfSSL_get_shutdown将connReset计入RECEIVED_SHUTDOWN，因此该标志也不足以证明收到经过认证的close_notify。
- 告警历史初始值为-1，但接收告警历史可能在TLS1.3明文告警拒绝检查前写入。禁止仅依据last_rx.code判断认证成功。
- 当前隔离配置没有启用OPENSSL_EXTRA、WOLFSSL_WPAS_SMALL或WOLFSSL_SHUTDOWNONCE。后续连接驱动必须独立验证对端关闭通知，未经认证的EOF、连接重置和明文告警均不得作为正常TLS关闭。上述为源码核查结论，实际互操作及故障注入验收尚未完成。

### 第一阶段真实TLS互操作验收

- 使用实际wolfSSL 5.9.6协议对象与独立Python OpenSSL 3.5.5客户端，通过本地socketpair完成真实TLS1.3握手及AES-128-GCM-SHA256双向加密通信。
- 客户端启用CERT_REQUIRED及主机名验证，显式信任隔离测试证书yuanxiangos-test.invalid。
- 真实互操作专项3/3通过：双向认证关闭成功、未经认证的传输EOF拒绝、1500ms关闭等待期限实际1502ms触发拒绝。
- 三组测试均确认TLS资源完整回收，有界堆剩余使用量为0。
- 宿主单调时钟通过独立C编译单元提供，避免wolfSSL TIME_OVERRIDES与libc struct tm定义冲突。正式TLS配置保持不变。
- 当前结果仅覆盖宿主真实协议互操作，不代表YuanxiangOS Ring3网络TLS或正式HTTPS监听已经通过验收。

- 扩展真实TLS互操作专项5/5通过：认证关闭、裸传输EOF、关闭超时、未经认证的明文close_notify注入、关闭阶段额外加密应用数据。
- 1500ms关闭期限实际1501ms触发拒绝；全部5组测试结束后有界堆剩余使用量均为0。
- 当前关闭策略为严格peer-first：先通过读取路径确认经过认证的对端close_notify，再发送本端关闭通知。对端不配合时有界超时退出，不宣称正常TLS关闭。
- 下一阶段：将TLS连接、绝对期限、Socket等待和RequestHandler组合为独立请求处理驱动，继续隔离实验构建与正式镜像。

#### 登录会话响应交付与失败撤销验收
- RequestHandler最新宿主专项8/8通过，使用GCC C++17、-O2、-Wall、-Wextra、-Werror编译，实验产物位于build/phase73-web-host/。
- 登录响应尚未完成交付时，清理或取消操作撤销对应会话。内部撤销复用认证协调器最近观测的单调时间，避免旧登录时间造成虚假时钟回退及凭据停用。
- 取消交付清除敏感响应存储，重复清理保持安全；成功交付后清除令牌副本及响应缓冲区，同时保留有效会话。
- 原有不安全传输拒绝、错误请求令牌隔离、独立状态授权、注销及可信UTC丢失测试全部继续通过。
- RequestHandler实例实测8840字节，仍必须使用服务持久存储区或有界堆，不得直接放入16KiB用户栈。
- 当前仅完成请求处理层交付生命周期宿主验收。下一步接入真实TLS连接驱动，只有完整响应发送及认证关闭成功后才允许提交登录交付。正式HTTPS继续禁用。

#### TLS与Web请求处理链宿主互操作验收
- 新增RequestDriver，组合真实TLS握手、固定绝对读取期限、有界HTTP解析、身份会话、响应发送及认证关闭。每个连接仅允许执行一次请求处理。
- freestanding编译通过，RequestDriver::run单函数静态栈消耗1120字节，observe为32字节，fail为48字节。RequestHandler继续使用持久存储区。
- 实际wolfSSL与独立OpenSSL 3.5.5客户端通过socketpair完成真实TLS1.3请求处理专项7/7。客户端执行证书及主机名验证，协商TLS_AES_128_GCM_SHA256。
- 分片登录及正常认证关闭后保留1个会话；裸EOF、关闭超时、明文关闭告警注入、额外加密应用数据、不完整请求及流水线请求均安全失败，最终会话数为0。
- 七组测试全部确认TLS堆剩余使用量为0，响应缓冲区清空。
- 测试入口：tests/x86_64/tls_request_driver_test.cpp及tests/x86_64/test_tls_request_driver.py，产物隔离在build/phase73-web-host/。
- 当前认证及可信UTC仍使用宿主夹具；本结果证明真实加密传输与请求交付生命周期，不代表真实远程身份验证、浏览器兼容性、Ring3网络监听或正式HTTPS已经验收。

#### SocketPeer远端端点元数据验收
- 新增AMD64 syscall 67（SocketPeer），固定8字节Peer结构，返回内核TCP连接观测的IPv4地址及端口，不依赖HTTP请求头提供的身份信息。
- 保留端点所有者及代际句柄检查，拒绝非连接状态、陈旧句柄及非法用户内存参数。
- lwIP正常配置与无lwIP配置独立内核构建均通过，两个Ring3网络探针编译链接通过。
- QEMU BIOS专项8/8通过：出站4/4、入站4/4，分别覆盖Desktop/Headless及E1000/VirtIO-net组合。原SocketWait取消及回收标记、TCP回显和进程正常退出均通过。
- 构建入口为sdk/build/build_socket_peer_test_images.py，入站测试为tests/x86_64/test_socket_peer_server_qemu.py，出站复用test_socket_wait_qemu.py --require-peer。产物及日志位于build/phase73-peer/。
- 当前专项尚未单独覆盖真实跨进程句柄访问及UEFI，保留至后续综合安全回归。正式HTTPS仍未启用。

#### TLS主动关闭兼容性回归
- Connection关闭状态机改为主动发送close_notify，再通过TLS读取路径独立验证对端关闭通知。不会仅凭wolfSSL_shutdown返回成功就认定对端已认证关闭。
- freestanding编译通过，shutdown单函数静态栈消耗48字节。
- 实际wolfSSL与OpenSSL 3.5.5请求驱动互操作8/8通过，新增server-first场景验证客户端等待服务端关闭通知后再主动回应。
- 两种正常关闭顺序均保留1个登录会话；裸EOF、关闭超时、明文告警注入、额外应用数据、不完整请求及流水线请求均不保留会话。
- 全部8组测试TLS堆剩余使用量为0。本结果仍属于宿主互操作验收，不代表实际浏览器或Ring3 HTTPS服务已经通过验收。

#### Web管理私有配置生命周期基础
- 新增sdk/include/yuanxiangos/web_configuration.h，定义2656字节固定宽度配置，版本1，固定8443端口，证书最大2048字节，私钥最大512字节，PBKDF2迭代次数600000。
- 配置包含显式principal、32字节salt及32字节verifier，不保存明文密码。拒绝非法版本、端口、长度、保留字段、全零凭据及非零尾部填充。
- 新增kernel/services/web_configuration_slot.h，实现内核私有配置槽、独占PID绑定、非消耗式peek、成功复制后consume及所有者释放清理。
- 宿主专项web_configuration_slot_test通过6/6，包含100轮所有者生命周期测试。当前仅验证配置结构和生命周期策略，不代表证书密码学有效性、实际Ring3配置领取或者可信UTC已经验收。

#### TLS ServerContext证书及私钥生命周期
- 新增ServerContext，使用现有wolfSSL原生接口限制TLS1.3及TLS13-AES128-GCM-SHA256，加载DER证书和私钥并检查匹配关系，不扩大OPENSSL_EXTRA等编译功能。
- 宿主专项6/6通过，覆盖默认关闭、可信UTC门控、非法配置及DER、100轮上下文与连接生命周期、102个分配故障点全部拒绝并恢复。
- 测试结束堆使用量0字节，峰值6080字节。freestanding编译通过，configure/clear/create_connection单函数静态栈分别为64/16/8字节。
- 当前可信UTC参数仍由宿主夹具提供。证书有效期检查、不同有效私钥的匹配负向测试及实际Ring3配置领取仍需补充，不能依据当前结果启用正式HTTPS。

#### X.509证书有效期检查基础
- 新增CertificateValidity，复用wolfCrypt DER解析及日期转换接口，限制规范UTC日期编码，并使用YuanxiangOS UTC日历转换生成有效期边界。
- 真实证书有效期与独立OpenSSL检查一致：2026-12-29 03:12:09 UTC至2027-01-05 03:12:09 UTC。
- 宿主专项6/6通过，覆盖可信UTC门控、有效期首尾边界、非法时间窗口、截断及畸形DER、100轮解析生命周期、51个分配故障点全部拒绝并恢复。
- 堆使用峰值3312字节，结束时为0。freestanding编译通过，证书解析单函数静态栈1328字节，日期转换112字节。
- 本模块只检查有效期，不建立证书链信任或UTC来源可信性。下一步接入ServerContext启动及运行时安全门控。

#### ServerContext证书有效期集成验收
- ServerContext启动及新连接创建均要求可信UTC及有效证书时间窗口，拒绝未生效、已过期证书和不可信时间。
- 最新宿主专项7/7通过，覆盖100轮上下文与连接生命周期，153个分配故障点全部拒绝并恢复。
- 堆使用峰值6080字节，结束时为0。清理上下文时同步清除证书有效期状态。
- 正式可信UTC提供者尚未建立，证书有效期检查不能替代可信时间来源和证书链验证；正式HTTPS继续禁用。

#### WebManagement独立可执行身份及配置领取接口
- 新增独立WebManagement可执行文件SHA-256及长度校验，仅授予ServiceInspect，不授予ServiceControl。宿主身份专项4/4通过，128处单字节修改全部拒绝，Terminal原有授权保持独立。
- 新增WebGetConfiguration syscall 68及SDK封装，配置槽仅在YUANXIANGOS_WEB_MANAGEMENT_FIXTURE条件下启用，完整用户内存复制成功后才消耗配置，进程回收时清除所属配置。
- 普通lwIP内核独立编译及Multiboot2检查已通过。实际Ring3配置领取、失败复制重试及跨进程拒绝尚待验收。

#### Web管理实验时间观测与内核接口编译
- 新增WebObserveTime syscall 69，固定24字节时间观测结构，包含64位单调毫秒、UTC epoch、fixture标记及保留字段。
- 实验时间提供器采用内核授权PID绑定的UTC锚点与100Hz单调时钟组合，不接受HTTP请求或用户进程指定时间，不作为正式UTC信任来源。
- 普通lwIP内核编译及Multiboot2检查通过；启用YUANXIANGOS_WEB_MANAGEMENT_FIXTURE的process64.cpp独立编译通过，覆盖配置领取、时间观测及进程回收条件分支。
- 当前尚未完成实验时间提供器的实际Ring3运行验收，未授权Web监听，正式HTTPS继续禁用。

#### 独立Ring3 WebManagement应用构建
- 新增make -C apps/web_management/tls web-fixture独立构建入口，真实wolfSSL、PBKDF2、证书期限检查、SocketPeer、请求处理及实验时间适配器完整链接通过，无未解析符号。
- WebManagement.gapp为AMD64静态ET_EXEC，入口0x8000000000，包含独立RX及RW两个LOAD段，不包含W+X段。
- service单函数静态栈448字节，_start为176字节；这些数字不代表完整TLS调用链峰值。
- 独立可信应用摘要生成通过。当前尚未完成内核授权启动、实际网络握手及Ring3运行验收。

#### WebManagement独立镜像及打包隔离
- Desktop、Headless混合启动专项ISO均已构建成功，并通过打包内容回读校验。
- test_web_management_package_policy.py通过8/8项负向测试，拒绝缺失授权、错误内核、错误输出路径、冲突授权及额外应用。
- 正式ISO SHA256：C2378AE396779A1944489D9900EE1876EAA38FB1B361D4E4F93642E6395608E5。
- 正式kernel.bin SHA256：0802F6936A841E55DD0649D653E65E7E35C074CBF3415CFDA04293B11A3F686E。
- 实验凭据及合成UTC仅允许进入独立实验镜像，不代表生产HTTPS部署已获许可。
- 下一验收门槛：真实QEMU Ring3 TLS 1.3握手、HTTP认证、状态查询、会话注销和资源回收。

#### BIOS Desktop真实Ring3 HTTPS验收通过
- QEMU E1000、SeaBIOS、Desktop、512MiB、单CPU，真实wolfSSL TLS 1.3，客户端验证证书及主机名。
- GET /返回200；无令牌状态查询返回400；错误密码返回401；正确密码返回200；授权状态查询返回200；注销返回200；注销后旧令牌返回401。
- 连续32次TLS连接全部完成，应用堆基线检查通过，收到FIXTURE LIFECYCLE PASS和WEB-MANAGEMENT-FIXTURE PASS，完成进程及socket回收。
- 首次认证超时原因已通过复测定位为TCG环境下600000轮PBKDF2计算耗时超过宿主30秒读取预算。错误密码完整请求34.015秒，正确密码34.454秒，两次均出现KDF BEGIN/END；普通请求1.609至1.719秒。
- 仅将宿主登录测试读取超时调整为90秒，未降低密码派生轮数，未扩大Ring3栈，未改变TLS握手、读取、发送、关闭操作预算。
- 本结果不代表真实硬件认证延迟，不代表生产部署可用性；仍需Headless、UEFI、Virtio-net及综合安全回归。

#### Ring3真实HTTPS多环境回归
- SeaBIOS Desktop E1000：PASS，32次TLS连接。
- SeaBIOS Headless E1000：PASS，32次TLS连接，错误/正确密码请求耗时33.031/33.250秒。
- UEFI x64 Desktop E1000：PASS，32次TLS连接，错误/正确密码请求耗时31.703/32.656秒。
- UEFI x64 Headless Virtio-net：PASS，32次TLS连接，错误/正确密码请求耗时33.235/33.859秒。
- 四组累计128次真实TLS连接全部完成，各组均确认认证、只读状态查询、注销、旧令牌拒绝、应用堆及监督进程生命周期回收。
- 后三组增加严格断言：32次REQUEST COMPLETE、0次REQUEST REJECTED、2次KDF BEGIN/END配对、正确启动模式及实际网卡驱动标记。
- 打包负向测试8/8再次通过，正式ISO及kernel.bin与既有SHA256基线完全一致。
- 以下仍未验收：浏览器管理页面、真实跨进程私有配置访问拒绝、不同有效私钥匹配拒绝、异常网络连接综合回收及生产可信UTC。正式HTTPS保持禁用。

#### Web管理页面实现与响应编码验收
- 新增management_page.h静态HTML及JavaScript，提供登录、只读系统状态查询、刷新和注销入口，不提供服务控制或更新操作。
- 页面使用同源Fetch、内存Bearer令牌、禁止Cookie及持久化令牌存储，状态输出使用textContent，不使用动态HTML注入。
- 页面CSP采用精确SHA256脚本白名单、connect-src 'self'、default-src 'none'、frame-ancestors 'none'、base-uri 'none'及form-action 'none'；API响应保留原有严格隔离CSP。
- Web response encoder宿主回归6/6已通过，保持4096字节响应体及4608字节WireBuffer预算不变。
- 浏览器脚本实际执行、浏览器TLS关闭兼容性及交互流程仍需独立验证，不能仅凭静态页面编码成功认定浏览器验收完成。

- 页面接入后RequestHandler宿主回归8/8通过，实例大小仍为8840字节。
- 新版实验Desktop和Headless混合镜像构建及回读校验通过。
- BIOS Desktop E1000真实TLS回归通过32次连接，并验证实际传输HTML中的JavaScript SHA256与响应CSP完全一致。
- 页面接入后登录、状态查询、注销及资源回收继续通过。浏览器实际交互尚待验收。

#### 有效但不匹配的ECC私钥拒绝验收
- 新增可重复宿主构建入口tests/x86_64/build_tls_server_context_test.py。
- ServerContext真实wolfSSL专项8/8通过，使用独立生成的有效P-256 DER私钥验证证书与私钥不匹配时拒绝启动，同时销毁旧上下文。
- 100轮上下文生命周期及153个分配故障点全部通过，最终堆使用量0字节，峰值6080字节。
- 未修改原有TLS证书或私钥，正式HTTPS继续禁用。

#### Chromium真实浏览器兼容性问题定位
- Chrome 159.0.8154.113真实Headless浏览器成功加载管理页面，CSP及JavaScript执行未出现错误。
- POST /api/login返回200，但随后GET /api/status返回401。
- Guest阶段诊断确认PBKDF2正常完成、HTTP响应完整发送，但TLS双向认证关闭失败，导致现有RequestHandler撤销尚未提交的登录会话。
- 当前不能认定浏览器登录验收通过。后续需要明确应用层响应交付确认机制，不能将未经认证的TCP EOF直接视为TLS正常关闭，也不能简单取消登录失败撤销。

#### 浏览器兼容的应用层会话确认基础
- 新增POST /api/confirm，使用独立TLS连接和Bearer令牌显式确认登录响应已收到。
- 完整响应发送后，若服务端已发送close_notify且底层读取实际返回EOF，允许实验服务暂存15秒待确认令牌；该令牌不能授权受保护状态查询。
- 保留严格TLS关闭结果，未经认证的EOF仍不是正常TLS关闭。连接重置、协议错误、完整性错误、写入失败及超时不得直接激活会话。
- 保留8个会话容量、256位随机令牌、5分钟空闲及30分钟绝对生命周期。
- SessionTable宿主专项10/10、RequestHandler专项9/9通过，RequestHandler仍为8840字节。实际freestanding应用编译链接通过。
- 管理页面加入独立确认请求并同步CSP哈希。真实浏览器复测及TLS负向回归尚待完成。

#### Chrome真实浏览器管理验收通过
- Chrome 159.0.8154.113、Node.js 26.2.0原生CDP、QEMU SeaBIOS Headless E1000，真实Ring3 TLS1.3管理页面交互通过。
- GET /、POST /api/login、POST /api/confirm、GET /api/status、刷新状态及POST /api/logout全部返回200。
- 浏览器密码输入清除、内存令牌、无Cookie及持久化令牌、注销后DOM状态清除全部通过，无JavaScript异常及CSP安全错误。
- 根因确认为TLS关闭期间WaitPolicy收到Disconnected后提前终止，未执行底层最终读取。仅在关闭阶段增加一次有界最终TLS读取，保持原始绝对deadline及通用Socket API不变。
- 实际日志确认服务端已发送close_notify，随后底层读取返回0、wolfSSL错误-397。TLS关闭仍记为未认证关闭，仅登录响应进入15秒待确认状态。
- 独立TLS确认请求成功后才允许状态查询。浏览器验收不等同于双向TLS认证关闭成功。
- 服务生命周期及监督进程回收通过。本轮未改变正式HTTPS禁用策略、密码派生轮数或系统证书信任库。
- 剩余：新增确认路径的真实TLS负向回归、实际跨进程资源授权检查及最终正式构建隔离复核。

#### 浏览器兼容会话确认真实TLS安全回归
- 新增可重复构建入口tests/x86_64/build_tls_request_driver_test.py。
- wolfSSL与独立OpenSSL 3.5.5真实TLS互操作12/12通过。
- 默认严格模式原8组全部继续通过，未经认证的裸EOF仍撤销登录会话。
- 显式确认模式新增4组全部通过：完整响应后的普通EOF仅暂存待确认令牌；关闭超时、伪造明文关闭告警及额外加密应用数据全部撤销会话。
- 待确认令牌无法直接授权访问，错误令牌及不安全传输不能确认，正确确认后才允许访问。
- 全部12组TLS堆最终使用量为0。连接重置、实际跨进程资源所有权及最终镜像隔离复核仍待补充。

#### TLS连接重置与IO分类回归
- 最新真实wolfSSL/OpenSSL互操作13/13通过，新增IPv4 TCP回环连接SO_LINGER零超时主动RST测试。
- 确认模式下TCP RST不产生待确认会话，登录令牌撤销，最终会话数0、TLS堆剩余0字节。
- IO适配器专项6/6通过，实际EOF标记、标记清除、连接重置、超时及非法传输返回值分类正确。

#### 实际Ring3私有配置及最小权限隔离验收
- 新增sdk/build/generate_web_ownership_probe.py，生成231字节独立AMD64 CPL3负向授权探针，仅进入WebManagement实验内核。
- 在合法服务首次执行前，普通无权限进程实际调用WebGetConfiguration、WebObserveTime、ServiceInspect、ServiceControl、SocketListen，全部返回PermissionDenied。
- 监督器确认合法服务尚未dispatch、配置仍可领取、实验时间仍归属合法PID，探针正常退出并完整回收。
- 合法WebManagement服务额外执行ServiceControl拒绝检查，确保可信应用仅拥有ServiceInspect。
- BIOS Headless E1000真实网络回归32次TLS连接全部通过，两个WEB-OWNERSHIP权限标记及最终生命周期标记均已观察到。
- 当前专项不包含真实跨进程SocketPeer句柄访问，下一步单独补齐。

#### 实际已连接SocketPeer跨进程所有权验收
- 新增仅实验内核可用的fixture_connected_handle诊断接口及独立CPL3探针，不增加公开系统调用，不修改正式socket所有权判断。
- 真实TCP连接建立并被合法服务accept后，监督器取得实际动态句柄，确认合法所有者能够查询非零远端IPv4地址及端口。
- 独立非授权Ring3进程使用同一有效句柄及合法私有输出缓冲区执行SocketPeer syscall 67，返回PermissionDenied。
- 监督器再次确认合法所有者仍可查询该连接，非授权进程无残留socket且已正常回收。
- BIOS Headless E1000随后完成正常TLS握手、HTTP请求及32次连接生命周期，所有三个WEB-OWNERSHIP权限标记及最终监督器PASS均已观察到。

## Phase 7.3 最终验收结论

- 最新 BIOS Headless E1000、UEFI Desktop Virtio-net、UEFI Headless Virtio-net 全部通过真实 TLS 网络验收，每组完成32次连接，共96次。
- Chrome及Microsoft Edge真实浏览器管理验收通过，包括登录、独立确认、授权状态查询、刷新、注销、密码清除及DOM清理。
- 浏览器兼容路径不将缺失close_notify视为认证关闭成功；登录令牌保持待确认状态，必须通过独立TLS连接显式确认后才能访问授权资源。
- 三项Ring3所有权隔离标记全部通过，包括真实已连接socket跨进程SocketPeer访问拒绝、合法所有者连接保留及非法探针回收。
- 实验镜像打包隔离规则8/8通过。
- 普通AMD64 lwIP内核独立编译通过，Multiboot2验证通过，全部五类Web实验诊断标记均不存在。
- 正式ISO SHA256保持 C2378AE396779A1944489D9900EE1876EAA38FB1B361D4E4F93642E6395608E5。
- 正式kernel.bin SHA256保持 0802F6936A841E55DD0649D653E65E7E35C074CBF3415CFDA04293B11A3F686E。

Phase 7.3实验实现及专项安全验收完成。正式HTTPS部署仍受wolfSSL许可证、可信UTC、生产证书及凭据配置约束，不得将实验镜像或合成时间用于生产环境。
