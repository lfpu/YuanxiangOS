# YuanxiangOS Application Framework V1

版本：1.0
日期：2026-12-18
状态：第一阶段接口契约，待实现。

## 1. 目标与范围

建立统一的应用注册、启动、窗口管理、绘制、事件处理和资源释放接口，将 Terminal、Files、About 从 Pacific 桌面管理器中解耦。

保留现有 Pacific GUI、启动 Logo、Dock、顶部菜单栏、窗口交互、文件浏览以及已经通过 QEMU 验证的 1920x1080 24/32-bit Framebuffer。

当前阶段所有应用仍然属于静态链接的可信 Ring 0 内核态应用。不实现独立进程、ELF Loader、用户态隔离、动态链接或完整 SDK。统一源码接口不是稳定的二进制 ABI，也不具备第三方应用安全隔离能力。

## 2. 当前实现与耦合关系

以下行号基于本次读取的 555 行 kernel/gui.cpp。

| 功能 | 文件及位置 | 实现与耦合关系 |
|---|---|---|
| 系统启动 | kernel.cpp:9-26 | 初始化设备及 FS，进入 GUI::init 和 GUI::run |
| 应用定义 | gui.cpp:11-17 | Terminal、Files 枚举直接作为窗口数组索引 |
| 应用状态 | gui.cpp:19-32 | Terminal 输入、Files 导航、About 模态状态均为 GUI 全局变量 |
| 启动与恢复 | gui.cpp:57-63 | openApp 根据固定应用 ID 初始化窗口与应用数据 |
| 关闭与最小化 | gui.cpp:64-65 | 直接修改窗口状态，无独立资源释放回调 |
| 最大化 | gui.cpp:66 | 保存恢复矩形并调整至桌面工作区 |
| 启动入口 | gui.cpp:187-205、406-422、456-470 | Dock 和开始菜单使用固定应用 ID |
| Terminal 绘制 | gui.cpp:233-267 | 系统信息、输入框、OK/Clear 按钮 |
| Terminal 输入 | gui.cpp:381、433-435、462、504-507 | 128 字节静态字符缓冲区及按键处理 |
| Files 导航 | gui.cpp:59-62 | 目录栈 8 项、文件列表 32 项及预览状态 |
| Files 绘制 | gui.cpp:269-333 | 直接访问 FS::Entry 与文件内容 |
| Files 输入 | gui.cpp:437-444、465-469、473、481-484、509-517 | 文件打开、返回、滚动、方向键及右键菜单 |
| About 绘制 | gui.cpp:348-356 | 320x160 居中模态窗口 |
| About 启动 | gui.cpp:382、397、412、421、470 | showAbout 设置全局模态标志 |
| About 关闭 | gui.cpp:392、472、490-498 | OK、Escape、Enter 关闭 |
| 全局渲染 | gui.cpp:357-370 | 按应用 ID 调用绘制函数，最终统一提交 Framebuffer |
| 输入路由 | gui.cpp:390-519 | 桌面管理器同时负责系统及应用内部交互 |
| 主循环 | gui.cpp:522-555 | 鼠标快照、键盘队列、dirty 重绘及 hlt |
| 文件系统 | fs.h:7-29、fs.cpp:6-53、76-140 | 静态只读目录树及 find/list/open/read |
| 键盘 | keyboard.cpp:17-55 | IRQ1、64 项环形缓冲区及扩展方向键 |
| 鼠标 | mouse.cpp:37-107 | IRQ12、PS/2 包解析及动态屏幕边界 |
| 中断 | idt.cpp:41-121 | 基础 ISR、PIC、IRQ 回调，没有进程调度 |
| 构建 | Makefile:9-25、64-80 | freestanding C++，无异常、RTTI及标准库 |
| 内核入口 | kernel_entry.asm:29-48、65-83 | Ring 0 GDT、32 KiB 栈，无用户态 TSS |

Terminal 当前不是完整 Shell。Files 为只读文件浏览器。About 为系统模态应用。Notepad、Calculator 菜单项当前禁用，不属于本次实现范围。

Terminal 关闭后输入内容可能保留；Files 重新打开回到根目录；最小化不重置业务状态。重构必须保留这些语义。

## 3. 模块划分及职责边界

建议新增以下模块：

- kernel/application.h：应用公共类型、Application、ApplicationContext、ApplicationDescriptor。
- kernel/app_event.h：统一事件类型及事件载荷。
- kernel/application_manager.h/.cpp：应用注册表、实例池、启动、生命周期及资源回收。
- kernel/window_manager.h/.cpp：窗口池、逻辑句柄、焦点、Z 序、模态、拖动及窗口状态。
- kernel/app_services.h/.cpp：窗口、绘图、文件及系统信息服务。
- kernel/apps/terminal.h/.cpp：Terminal 私有状态及回调。
- kernel/apps/files.h/.cpp：Files 私有状态及回调。
- kernel/apps/about.h/.cpp：About 私有状态及回调。
- kernel/gui.cpp：保留 Pacific 桌面外壳、Dock、开始菜单、系统菜单及主循环协调。

### 3.1 模块依赖关系

输入方向：IRQ -> Keyboard/Mouse -> GUI 输入采集 -> WindowManager -> ApplicationManager -> 应用事件回调。

渲染方向：GUI -> WindowManager 窗口装饰 -> ApplicationManager -> 应用绘制回调 -> AppServices -> VGA 后备缓冲区。

启动方向：Dock/Launcher -> ApplicationManager 注册表 -> launch(AppId) -> 创建实例及窗口。

文件访问：Application -> AppServices -> FS。

ApplicationManager 不负责像素绘制、硬件输入解析或具体应用业务。WindowManager 不直接调用 Terminal 或 Files 专用函数。应用不得访问其他应用对象、GUI 私有窗口数组或直接操作硬件端口。只有 GUI 渲染协调器负责最终 swap_buffers。

## 4. 公共类型契约

以下接口均为待实施的源码契约，建议统一使用 namespace YuanxiangOS。

    using AppId = uint32_t;
    using AppInstanceHandle = uint32_t;
    using WindowHandle = uint32_t;
    using FileHandle = uint32_t;

    enum class Result : int32_t {
        Ok = 0, InvalidArgument = -1, InvalidHandle = -2,
        Duplicate = -3, CapacityExceeded = -4,
        NotFound = -5, PermissionDenied = -6,
        Unsupported = -7, Failed = -8, Busy = -9,
        ReadOnly = -10
    };

    struct Rect { int32_t x, y, width, height; };
    struct Size { int32_t width, height; };

    enum class AppInstanceState : uint8_t {
        Free, Creating, Running, Closing
    };

    enum class WindowState : uint8_t {
        Hidden, Normal, Minimized, Maximized
    };

    enum class AppKind : uint8_t {
        NormalWindow, ModalDialog
    };

    enum class IconId : uint8_t {
        Terminal, Files, About, Generic
    };

AppId 为稳定逻辑标识，不等于数组下标。内置应用 ID：Terminal=1、Files=2、About=3，0 保留。

所有句柄的 0 值无效。建议低 8 位记录 slot+1，高 24 位记录非零 generation。每次释放更新 generation，检查槽位、占用状态、generation 和所有者。generation 耗尽时退休槽位，避免旧句柄重新有效。

第一阶段每个应用描述符允许一个活动实例，每个实例拥有一个主窗口。实例和窗口分别拥有独立句柄，禁止将内部对象指针作为公开句柄。

## 5. Application、ApplicationContext 与 ApplicationDescriptor

    struct AppServices;
    struct AppEvent;
    struct DrawContext;

    struct ApplicationContext {
        AppId app_id;
        AppInstanceHandle instance;
        WindowHandle window;
        const AppServices* services;
    };

    struct Application {
        void* state;
    };

    struct ApplicationDescriptor {
        AppId id;
        const char* name;
        const char* window_title;
        IconId icon;
        AppKind kind;
        Size default_size;
        Size compact_size;
        uint32_t state_size;
        uint32_t state_alignment;
        bool show_in_dock;
        bool show_in_launcher;
        bool resizable;
        bool minimizable;
        bool maximizable;
        Result (*on_create)(Application&, ApplicationContext&);
        Result (*on_start)(Application&, ApplicationContext&);
        void (*on_draw)(Application&, const ApplicationContext&, const DrawContext&);
        void (*on_event)(Application&, ApplicationContext&, const AppEvent&);
        void (*on_update)(Application&, ApplicationContext&);
        bool (*on_close_request)(Application&, ApplicationContext&);
        void (*on_destroy)(Application&, ApplicationContext&);
    };

### 5.1 生命周期回调职责

- on_create：每次新实例仅执行一次，初始化私有状态。此时窗口尚未创建，ctx.window 为 0。
- on_start：窗口分配并绑定后执行一次，准备应用初始内容。失败时统一回滚。
- on_draw：绘制当前窗口客户区，不得阻塞、递归渲染或销毁实例。
- on_event：处理目标窗口事件，不在 IRQ 上下文执行，不保存临时事件对象的地址。
- on_update：可选周期更新，每次 GUI::update 执行一次，必须快速返回。当前不存在可靠毫秒计时接口。
- on_close_request：可选关闭确认，返回 true 允许关闭，false 保留原实例。
- on_destroy：每个已尝试 create 的实例最多执行一次，支持部分初始化失败后的清理。

on_update 和 on_close_request 允许为空；其他回调必须给出具体实现或明确的空操作函数。关闭确认缺省为允许。

描述符使用静态生命周期，名称及标题指向静态只读字符串。ApplicationManager 负责提供满足大小和对齐要求的固定实例槽位。V1 状态对象仅允许平凡类型，使用显式初始化及清理，不依赖全局构造函数、RTTI、异常或动态分配。

## 6. ApplicationManager 接口

    class ApplicationManager {
    public:
        static void init();
        static Result register_app(const ApplicationDescriptor& descriptor);
        static uint32_t registered_count();
        static const ApplicationDescriptor* descriptor_at(uint32_t index);
        static const ApplicationDescriptor* find_descriptor(AppId id);
        static AppInstanceHandle find_instance(AppId id);
        static Result launch(AppId id, AppInstanceHandle* out_instance);
        static Result request_close(AppInstanceHandle instance);
        static Result minimize(AppInstanceHandle instance);
        static Result restore(AppInstanceHandle instance);
        static Result activate(AppInstanceHandle instance);
        static Result dispatch(AppInstanceHandle instance, const AppEvent& event);
        static void draw(WindowHandle window, const DrawContext& context);
        static void update();
        static void flush_pending();
    };

注册时检查 ID 非零、重复 ID、描述符完整性、窗口尺寸、实例容量及对齐要求。描述符枚举只读，越界返回 nullptr。

launch 遇到已有 Running 实例时，仅恢复或激活窗口，不重复初始化；Creating 或 Closing 返回 Busy。创建失败时 out_instance 置零。

request_close 统一处理标题栏关闭、应用主动退出及 About 关闭。管理器负责取消捕获、移除旧事件、调用销毁回调、关闭剩余文件、释放窗口和实例槽位。

回调执行期间的生命周期变化加入固定容量延迟操作队列，在回调退出后的安全边界 flush_pending。禁止递归 flush；绘图阶段禁止生命周期变化。延迟操作返回成功仅表示请求已入队，不代表操作已完成。重复关闭不能导致重复销毁。

## 7. WindowManager 接口与窗口状态

    struct WindowSpec {
        const char* title;
        Size size;
        AppKind kind;
        bool minimizable;
        bool maximizable;
        bool resizable;
    };

    struct WindowInfo {
        WindowHandle handle;
        AppInstanceHandle owner;
        Rect frame;
        Size client_size;
        WindowState state;
        bool focused;
    };

    class WindowManager {
    public:
        static void init();
        static Result create(AppInstanceHandle owner,
                             const WindowSpec& spec, WindowHandle* out);
        static Result destroy(WindowHandle window, AppInstanceHandle owner);
        static Result query(WindowHandle window, WindowInfo* out);
        static Result focus(WindowHandle window);
        static Result minimize(WindowHandle window);
        static Result restore(WindowHandle window);
        static Result toggle_maximize(WindowHandle window);
        static void invalidate(WindowHandle window);
    };

WindowManager 独占窗口记录、几何信息、Z 序、焦点、模态和鼠标捕获状态。应用只通过绑定所有者的服务接口访问自身窗口，不能取得内部 WindowRecord 指针。

保留 Pacific 当前布局规则：普通模式顶部栏 28px、底部保留区 92px、标题栏 44px；紧凑模式分别为 22px、54px、24px。所有几何计算使用 VGA 实际宽高。

Terminal 默认外框 760x420，Files 默认 960x600，保留现有屏幕边距及紧凑模式计算逻辑。最大化必须保留顶部栏和 Dock 工作区，拖动不得使窗口超出有效范围。

About 保持 320x160 居中模态面板，不显示普通窗口交通灯，不允许拖动、最小化或最大化。关闭后恢复此前有效焦点，否则选择最上层可见普通窗口。

Hidden 用于尚未完成创建事务的窗口；Running 实例可以拥有 Normal、Minimized、Maximized 窗口。Minimized 不等于应用退出，必须保留业务状态、原窗口位置及此前 Normal/Maximized 状态。恢复不触发 create/start。窗口尺寸变化发送 Resize，焦点变化发送 FocusLost/FocusGained。

## 8. 统一应用事件

    enum class AppEventType : uint16_t {
        KeyDown, KeyUp, TextInput,
        MouseMove, MouseDown, MouseUp, PointerCancel,
        FocusGained, FocusLost, Resize,
        Minimized, Restored, Maximized,
        CloseRequest, ContextAction
    };

    struct AppEvent {
        AppEventType type;
        WindowHandle window;
        int32_t x, y;
        int32_t width, height;
        uint32_t key;
        uint32_t character;
        uint32_t buttons;
        uint32_t modifiers;
        uint32_t action_id;
    };

未使用字段必须置零。鼠标坐标为目标窗口客户区局部坐标，捕获期间允许超出客户区。buttons 位 0 为左键，位 1 为右键。特殊键与普通字符输入须明确区分，避免同一按键被重复处理。

当前 Keyboard 驱动仅提供字符及扩展方向键，不具备完整 KeyUp、修饰键快照及 Unicode 输入。V1 保留这些事件类型作为扩展点，但不得生成未经驱动提供的虚假事件。

GUI 主循环负责获取一致鼠标快照，每次最多消费 64 个键盘输入项。应用回调和绘制期间保持中断正常工作，禁止在 IRQ 中直接执行应用业务。当前快照机制不能保证捕获两次 update 之间的所有按钮变化。

输入优先级：活动模态 -> 系统菜单 -> Dock/桌面 -> 窗口装饰 -> 窗口客户区。键盘只发送到有效焦点应用。Tab/ShiftTab 保留全局焦点切换功能；Escape 优先关闭模态和系统菜单，再由具体应用处理。

鼠标按下后捕获目标，释放时交给同一有效目标。焦点丢失、模态抢占、窗口隐藏、关闭或按钮冲突时取消捕获并通知 PointerCancel。严禁向过期句柄派发事件。

应用右键菜单选择通过 ContextAction 和稳定 action_id 分发，桌面不再包含 Files 专用业务操作。CloseRequest 最终由 on_close_request 决策，不得通过多个回调重复销毁实例。最小化应用不绘制、不接收普通输入，但可继续快速执行可选 update。

## 9. 系统服务接口

    struct DrawContext {
        WindowHandle window;
        Size client_size;
        bool focused;
        bool compact;
    };

    struct FileInfo {
        char name[32];
        uint32_t size;
        bool is_directory;
    };

    struct SystemInfo {
        uint32_t screen_width;
        uint32_t screen_height;
        uint32_t bits_per_pixel;
        bool true_color;
    };

    struct AppServices {
        Result (*query_window)(const ApplicationContext&, WindowInfo*);
        Result (*request_close)(const ApplicationContext&);
        Result (*invalidate)(const ApplicationContext&);
        Result (*get_system_info)(SystemInfo*);
        Result (*fill_rect)(const ApplicationContext&, Rect, uint32_t rgb);
        Result (*draw_rect)(const ApplicationContext&, Rect, uint32_t rgb);
        Result (*draw_text)(const ApplicationContext&, int32_t x, int32_t y,
                            const char* text, uint32_t rgb);
        Result (*fill_rounded_rect)(const ApplicationContext&, Rect,
                                    int32_t radius, uint32_t rgb);
        Result (*draw_line)(const ApplicationContext&, int32_t x1, int32_t y1,
                            int32_t x2, int32_t y2, uint32_t rgb);
        Result (*list_files)(const ApplicationContext&, const char* path,
                             FileInfo* entries, uint32_t capacity,
                             uint32_t* written, bool* truncated);
        Result (*stat_file)(const ApplicationContext&, const char* path, FileInfo*);
        Result (*open_file)(const ApplicationContext&, const char* path, FileHandle*);
        Result (*read_file)(const ApplicationContext&, FileHandle,
                            void* buffer, uint32_t capacity, uint32_t* bytes_read);
        Result (*close_file)(const ApplicationContext&, FileHandle);
    };

应用统一通过 ApplicationContext.services 访问系统能力，不直接依赖 VGA、Mouse、Keyboard、FS::Entry 或内部 WindowRecord。

图形服务仅允许在有效绘制回调期间执行。检查实例与窗口所有权，完成客户区坐标转换、矩形相交及图元裁剪。文字、圆角矩形和线条均必须遵守裁剪边界，不得覆盖其他窗口或标题栏。颜色采用 RGB888 表示，内部可沿用 Pacific 调色板。公共 Button、Label、Icon 等绘图辅助函数可以继续复用。

V1 保留现有全屏软件后备缓冲区及按 Z 序重绘方式，不为每个窗口分配独立的 FHD 缓冲区。最终 swap_buffers 仅由 GUI 渲染协调器调用。

文件服务封装现有 FS::find/list/open/read。使用逻辑文件句柄和复制后的 FileInfo，不向应用暴露 FS::Entry 指针。EOF 返回 Ok 且 bytes_read=0。路径不存在返回 NotFound，目录作为普通文件打开返回 InvalidArgument。暂不支持写入，未来写入接口在只读文件系统上返回 ReadOnly。

文件句柄必须校验所有者及 generation。关闭应用时自动释放其剩余文件句柄。验证读取位置、缓冲区容量及路径长度，禁止读取超出文件范围的数据。

系统信息从 VGA 实际运行参数取得，不硬编码屏幕分辨率。

## 10. 固定容量资源管理

| 资源 | 容量 | 管理者 |
|---|---:|---|
| 应用描述符 | 16 | ApplicationManager |
| 活动实例 | 16 | ApplicationManager |
| 实例私有状态 | 每实例 4096 字节，16 字节对齐 | ApplicationManager |
| 窗口池 | 16 | WindowManager |
| 文件句柄 | 全局 64，每实例最多 8 | AppServices |
| 延迟操作队列 | 64 | ApplicationManager |
| 应用事件队列（如需要） | 128 | 输入路由层 |
| Terminal 输入缓冲区 | 128 字节 | Terminal |
| Files 导航深度 | 8 | Files |
| Files 目录记录 | 32 | Files |
| 窗口标题副本 | 64 字节 | WindowManager |
| FS 路径缓冲区 | 256 字节 | Files/服务层 |

实例私有状态池总容量为 65536 字节。通过 static_assert 验证各应用状态大小及对齐。超出容量返回 CapacityExceeded，不扩容、不覆盖其他实例。

所有持久状态放置于静态存储，不将大型数组放入当前 32 KiB 内核栈。禁止依赖 malloc/new 动态申请、STL 容器、异常、RTTI 或未经实现的全局构造函数机制。所有模块显式初始化。

队列满时允许合并连续 MouseMove 或重绘请求，但不能静默丢弃关闭及资源释放操作。普通输入溢出必须记录，并取消可能失效的鼠标捕获。V1 可以直接在 GUI 主循环同步派发输入，以降低复杂度。

## 11. 应用生命周期与资源规则

### 11.1 注册及启动

注册描述符 -> launch -> 检查已有实例 -> 分配实例槽位 -> 初始化私有状态 -> Creating -> on_create -> 分配隐藏窗口 -> 绑定 WindowHandle -> on_start -> Running -> 显示并激活 -> FocusGained -> 请求重绘。

创建事务中任意步骤失败时，不允许显示半初始化窗口。若已经进入 on_create，则执行一次 on_destroy，清理已登记文件、窗口和实例资源，更新 generation 并恢复 Free 状态。on_create 尚未执行时不调用 on_destroy。

on_create 阶段 ctx.window 为 0；on_start 阶段窗口有效但尚未显示。应用不得直接修改上下文中的实例身份、窗口句柄和服务表。

### 11.2 正常运行

GUI 输入采集 -> WindowManager 路由 -> on_event -> flush_pending -> on_update -> flush_pending -> 按 dirty 状态绘制窗口及应用内容 -> 桌面合成及 swap_buffers。

所有回调串行执行，不引入线程、锁或抢占式调度。应用回调必须及时返回，不允许阻塞 GUI 主循环。应用业务状态变化通过 invalidate 请求重绘。

### 11.3 最小化及恢复

最小化只改变 WindowState，不改变 Running 实例状态。保留业务数据及恢复矩形，取消输入捕获，并选择下一有效焦点。最小化后不执行绘制及普通输入处理。

再次点击 Dock 只执行 restore/activate，不再次调用 on_create 或 on_start。恢复至之前的 Normal 或 Maximized 状态。

### 11.4 关闭及释放

关闭确认 -> Closing -> 取消捕获 -> 移除失效事件 -> on_destroy -> 关闭剩余文件句柄 -> 销毁窗口 -> 更新 generation -> Free -> 激活下一有效窗口。

应用主动关闭自身时，必须延迟至当前回调退出后执行，不允许回调中的对象被提前释放。关闭被拒绝时保持 Running。已经进入 Closing 的实例不能重复执行关闭或销毁回调。

重新启动时 AppId 不变，InstanceHandle 和 WindowHandle 必须变化。任何旧句柄不得访问新实例。创建失败或容量耗尽不能影响其他应用。

## 12. Terminal、Files、About 迁移契约

### 12.1 Terminal

私有状态保存 input[128]、inputLen、控件捕获及必要布局状态。

保留现有标题、欢迎信息、真实屏幕分辨率、色彩模式、ASCII 输入、光标以及 OK/Clear、Backspace 和 Enter 清空行为。

现有关闭窗口后输入缓冲区可能保留。为避免行为回归，允许 Terminal 使用自身独立的有界静态会话缓存，在新实例初始化时恢复上次输入。缓存不得保存窗口或文件句柄，不得置于 GUI 全局状态内。最小化直接保留当前实例状态。

### 12.2 Files

私有状态包括目录路径、深度、列表、选中项、滚动位置、预览文件句柄及控件捕获。

on_start 进入根目录；最小化和恢复保留当前位置及预览；关闭时释放文件句柄，再次启动回到根目录。

保留 Home、Documents、Back、单击打开、键盘方向键、Enter、Backspace、Escape 返回、右键 Open/Refresh 及禁用 Properties 行为。

目录记录上限 32 项，导航深度上限 8。使用有界目录路径和组件偏移栈，不为每层复制完整路径。文件预览通过文件服务分块读取并在原有可视区域内截断显示。应满足每实例 4096 字节状态容量。

### 12.3 About

注册为单实例 ModalDialog，Dock 第三项、开始菜单 About 和桌面右键 About 均统一调用 launch(AppId=3)。

保留现有居中面板、系统版本、只读文件系统说明及 OK 按钮。OK、Enter、Escape 统一走关闭流程。模态期间阻止其他窗口输入；关闭后恢复此前有效焦点。重复启动只激活已有模态窗口，不创建第二个实例。

### 12.4 Pacific 桌面兼容性

默认 Dock 顺序仍为 Terminal、Files、About；About 不新增普通运行指示点。开始菜单保留现有禁用的 Notepad、Calculator 占位项、分隔线及系统操作项。

应用名称、标题、图标及启动入口由注册描述符提供。系统操作和禁用占位项属于桌面外壳，不应伪装为已实现应用。

新增应用通过注册表进入启动器，不需要修改 GUI 应用业务绘制或输入分支。若 Dock 空间不足，可以保留现有固定快捷项并通过启动菜单展示新增注册应用，禁止图标超出屏幕。

## 13. 实施顺序及验收标准

### 13.1 框架基础

- 实现公共类型、ApplicationManager、描述符注册表及固定容量实例池。
- 验证重复 ID、非法参数、容量耗尽、无效句柄、过期句柄及创建失败回滚。
- 验证每个新实例仅执行一次 create/start，关闭时仅执行一次 destroy。

### 13.2 窗口与服务层

- 提取 WindowManager，保持窗口默认尺寸、标题栏、焦点、Z 序、拖动、最大化及恢复行为。
- 实现窗口所有权验证、客户区裁剪及文件句柄管理。
- 迁移 Terminal、Files、About 的绘制和事件回调，移除 GUI 中对应的应用业务分支。
- 将 Dock 和启动菜单关联至应用注册表。
- 更新 Makefile，将新增模块纳入现有 ELF32 内核构建流程。

### 13.3 编译及运行回归

- 执行完整内核编译、链接及 Multiboot Header 合法性检查。
- 使用独立测试 ISO，不覆盖原有可用镜像。
- 验证 1920x1080 32-bit、1920x1080 24-bit、640x480 32-bit，以及测试环境支持的 800x600、1024x768、1280x800 模式。
- 使用串口 Framebuffer 参数及原始截图尺寸确认真实分辨率。
- 每个应用重复打开和关闭至少 20 次，确认没有资源泄漏、重复初始化、重复释放及旧句柄误用。
- 验证多个窗口交替激活、焦点切换、最小化恢复及输入路由。
- 验证 Terminal 输入、Backspace、Enter、OK/Clear 及关闭后重新打开行为。
- 验证 Files 根目录、Documents、文件预览、返回、方向键、滚动和右键菜单。
- 验证 About 的三个启动入口以及 OK、Escape、Enter 关闭，确认模态阻止其他窗口输入且关闭后恢复焦点。
- FHD 下 Files 默认矩形应保持 (480,208,960,600)，最大化矩形保持 (0,28,1920,960)。
- 对照 Pacific 原有截图检查壁纸、Dock、顶部菜单栏、启动 Logo、窗口样式及交互视觉回归。
- VirtualBox 实际运行验证与 QEMU 测试分别记录；不能以 QEMU 通过替代 VirtualBox 验收。

可以使用仅在专项测试构建中注册的轻量测试应用，验证新增应用不需要修改 GUI 业务分支。不要求实现正式 Notepad 或 Calculator。

## 14. 后续 SDK 扩展方案

### 阶段一：静态应用框架（本阶段）

统一应用源码接口、逻辑句柄、生命周期和事件模型。应用仍与内核静态链接，所有访问限制属于接口约束，不属于硬件权限隔离。

### 阶段二：可信独立应用加载

实现物理内存分配器、Kernel Heap、ELF32 加载器和版本化服务函数表。通过 Multiboot modules 或 initrd 导入独立编译程序，建立基础 SDK。

该阶段如果仍在 Ring 0 执行，则只能运行经过信任的应用原型，不能安全执行任意第三方程序。

### 阶段三：用户态与进程隔离

实现 Ring 3、TSS、分页、独立地址空间、进程上下文、异常终止、调度器及系统调用。

将 AppServices 转换为系统调用封装，实现用户指针校验、安全数据复制和按进程所有权验证的资源句柄。应用绘图迁移至独立窗口表面，由系统合成最终桌面。

### 阶段四：完整 YuanxiangOS SDK

提供 C/C++ 头文件、crt0、静态运行库、i686-elf 交叉编译工具链、应用链接脚本、GUI Framework、应用打包工具、开发模板及 API/ABI 文档。

保留当前接口中的稳定应用 ID、逻辑句柄、错误码及事件语义。未来 ABI 使用固定宽度字段、明确版本及长度的可序列化数据结构，不直接暴露 C++ 对象、函数指针或内核地址。

SDK 初期运行在 Windows 或 WSL Ubuntu 环境，无需在 YuanxiangOS 内实现编译器和 IDE。

## 15. 当前设计任务结论

本规范依据当前实际源码制定，覆盖应用注册、描述符、实例状态、窗口句柄、事件处理、绘图及系统服务、固定资源池、生命周期、失败回滚、现有应用迁移与后续 SDK 扩展。

本任务仅创建 APPLICATION_ARCHITECTURE.md，不修改内核、GUI、驱动、构建配置或测试镜像。上述接口及验收标准为后续实现要求，不代表已经实现或运行验证。
