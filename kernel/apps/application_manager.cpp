#include "application_manager.h"
#include "app_services.h"

namespace YuanxiangOS {
namespace {

using Manager = ApplicationManager;
constexpr uint32_t MaxGeneration = 0xFFFFFFu;

struct InstanceSlot {
    alignas(Manager::StateAlignment) uint8_t storage[Manager::StateCapacity];
    Application app;
    ApplicationContext context;
    const ApplicationDescriptor* descriptor;
    AppInstanceState status;
    uint32_t generation;
    bool retired;
};

enum class Operation : uint8_t { Launch, Close, Activate, Minimize, Restore };
struct PendingOperation {
    Operation operation;
    uint32_t target;
};

ApplicationDescriptor registry[Manager::RegistryCapacity];
InstanceSlot instances[Manager::InstanceCapacity];
PendingOperation pending[Manager::PendingCapacity];
ApplicationHost host;
uint32_t registry_count;
uint32_t pending_head;
uint32_t pending_count;
uint32_t callback_depth;
bool initialized;
bool host_bound;
bool drawing;
bool flushing;

struct CallbackGuard {
    CallbackGuard() { ++callback_depth; }
    ~CallbackGuard() { --callback_depth; }
};

AppInstanceHandle make_handle(uint32_t index) {
    return (instances[index].generation << 8) | (index + 1u);
}

InstanceSlot* resolve(AppInstanceHandle handle) {
    const uint32_t slot = handle & 0xFFu;
    if (!slot || slot > Manager::InstanceCapacity) return nullptr;
    InstanceSlot& instance = instances[slot - 1u];
    if (instance.status == AppInstanceState::Free || instance.retired ||
        instance.generation != (handle >> 8)) return nullptr;
    return &instance;
}

bool valid_size(const Size& size) {
    return size.width > 0 && size.height > 0;
}

bool valid_descriptor(const ApplicationDescriptor& d) {
    return d.id && d.name && d.name[0] && d.window_title && d.window_title[0] &&
           valid_size(d.default_size) && valid_size(d.compact_size) &&
           d.state_size <= Manager::StateCapacity && d.state_alignment &&
           d.state_alignment <= Manager::StateAlignment &&
           !(d.state_alignment & (d.state_alignment - 1u)) &&
           static_cast<uint32_t>(d.icon) <= static_cast<uint32_t>(IconId::LogViewer) &&
           static_cast<uint32_t>(d.kind) <= static_cast<uint32_t>(AppKind::ModalDialog) &&
           !(d.kind == AppKind::ModalDialog && (d.minimizable || d.maximizable || d.resizable)) &&
           d.on_create && d.on_start && d.on_draw && d.on_event && d.on_destroy;
}

bool valid_host(const ApplicationHost& h) {
    return h.services && h.create_window && h.show_window && h.activate_window &&
           h.minimize_window && h.restore_window && h.is_visible && h.cancel_input &&
           h.release_resources && h.destroy_window && h.invalidate_window;
}

Result enqueue(Operation operation, uint32_t target) {
    if (drawing) return Result::Busy;
    for (uint32_t i = 0; i < pending_count; ++i) {
        const PendingOperation& item = pending[(pending_head + i) % Manager::PendingCapacity];
        if (item.operation == operation && item.target == target) return Result::Ok;
    }
    if (pending_count == Manager::PendingCapacity) return Result::CapacityExceeded;
    pending[(pending_head + pending_count) % Manager::PendingCapacity] = {operation, target};
    ++pending_count;
    return Result::Ok;
}

void clear_storage(InstanceSlot& slot) {
    // No libc dependency; volatile stores prevent optimization into memset.
    volatile uint8_t* bytes = slot.storage;
    for (uint32_t i = 0; i < Manager::StateCapacity; ++i) bytes[i] = 0;
}

void release_slot(InstanceSlot& slot) {
    CallbackGuard guard;
    if (slot.context.window) host.cancel_input(slot.context.window);
    slot.status = AppInstanceState::Closing;
    ApplicationContext context = slot.context;
    slot.descriptor->on_destroy(slot.app, context);
    host.release_resources(slot.context.instance);
    if (slot.context.window) host.destroy_window(slot.context.window, slot.context.instance);
    clear_storage(slot);
    slot.app.state = nullptr;
    slot.context = {};
    slot.descriptor = nullptr;
    if (slot.generation == MaxGeneration) slot.retired = true;
    else ++slot.generation;
    slot.status = AppInstanceState::Free;
}

} // namespace

void ApplicationManager::init() {
    if (initialized) return;
    for (uint32_t i = 0; i < InstanceCapacity; ++i) {
        instances[i].generation = 1;
        instances[i].status = AppInstanceState::Free;
    }
    initialized = true;
}

Result ApplicationManager::bind_host(const ApplicationHost& value) {
    init();
    if (!valid_host(value)) return Result::InvalidArgument;
    if (callback_depth || flushing || pending_count) return Result::Busy;
    for (uint32_t i = 0; i < InstanceCapacity; ++i)
        if (instances[i].status != AppInstanceState::Free) return Result::Busy;
    host = value;
    host_bound = true;
    return Result::Ok;
}

Result ApplicationManager::register_app(const ApplicationDescriptor& descriptor) {
    init();
    if (callback_depth || flushing) return Result::Busy;
    if (!valid_descriptor(descriptor)) return Result::InvalidArgument;
    if (find_descriptor(descriptor.id)) return Result::Duplicate;
    if (registry_count == RegistryCapacity) return Result::CapacityExceeded;
    registry[registry_count++] = descriptor;
    return Result::Ok;
}

Result ApplicationManager::unregister_app(AppId id) {
    if (!id) return Result::InvalidArgument;
    if (callback_depth || drawing || flushing || pending_count) return Result::Busy;
    uint32_t index = 0;
    while (index < registry_count && registry[index].id != id) ++index;
    if (index == registry_count) return Result::NotFound;

    // V2 initially permits removal only when all application instances have
    // stopped. Registry compaction must not invalidate live descriptor pointers.
    for (uint32_t i = 0; i < InstanceCapacity; ++i) {
        if (instances[i].status != AppInstanceState::Free) return Result::Busy;
    }
    for (uint32_t i = index; i + 1 < registry_count; ++i) {
        registry[i] = registry[i + 1];
    }
    --registry_count;
    registry[registry_count] = {};
    return Result::Ok;
}

uint32_t ApplicationManager::registered_count() { return registry_count; }

const ApplicationDescriptor* ApplicationManager::descriptor_at(uint32_t index) {
    return index < registry_count ? &registry[index] : nullptr;
}

const ApplicationDescriptor* ApplicationManager::find_descriptor(AppId id) {
    for (uint32_t i = 0; i < registry_count; ++i)
        if (registry[i].id == id) return &registry[i];
    return nullptr;
}

AppInstanceHandle ApplicationManager::find_instance(AppId id) {
    for (uint32_t i = 0; i < InstanceCapacity; ++i)
        if (instances[i].status != AppInstanceState::Free && instances[i].context.app_id == id)
            return make_handle(i);
    return InvalidHandle;
}

Result ApplicationManager::query_context(AppInstanceHandle handle, ApplicationContext* out) {
    if (!out) return Result::InvalidArgument;
    *out = {};
    const InstanceSlot* slot = resolve(handle);
    if (!slot) return Result::InvalidHandle;
    *out = slot->context;
    return Result::Ok;
}

Result ApplicationManager::launch(AppId id, AppInstanceHandle* out_instance) {
    if (!out_instance) return Result::InvalidArgument;
    *out_instance = InvalidHandle;
    init();
    const ApplicationDescriptor* descriptor = find_descriptor(id);
    if (!descriptor) return Result::NotFound;
    if (!host_bound) return Result::Unsupported;
    if (drawing) return Result::Busy;
    if (callback_depth) return enqueue(Operation::Launch, id);
    const AppInstanceHandle existing = find_instance(id);
    if (existing) {
        const Result result = activate(existing);
        if (result == Result::Ok) *out_instance = existing;
        return result;
    }
    uint32_t index = 0;
    while (index < InstanceCapacity &&
           (instances[index].status != AppInstanceState::Free || instances[index].retired)) ++index;
    if (index == InstanceCapacity) return Result::CapacityExceeded;
    InstanceSlot& slot = instances[index];
    clear_storage(slot);
    const AppInstanceHandle handle = make_handle(index);
    slot.app.state = slot.storage;
    slot.descriptor = descriptor;
    slot.context = {id, handle, InvalidHandle, host.services};
    slot.status = AppInstanceState::Creating;
    Result result;
    {
        CallbackGuard guard;
        ApplicationContext context = slot.context;
        result = descriptor->on_create(slot.app, context);
        if (result == Result::Ok) {
            WindowHandle window = InvalidHandle;
            result = host.create_window(slot.context, *descriptor, &window);
            slot.context.window = window;
            if (result == Result::Ok && !window) result = Result::Failed;
        }
        if (result == Result::Ok) {
            context = slot.context;
            result = descriptor->on_start(slot.app, context);
        }
        if (result == Result::Ok) {
            slot.status = AppInstanceState::Running;
            result = host.show_window(slot.context.window);
        }
        if (result == Result::Ok) result = host.activate_window(slot.context.window);
        if (result == Result::Ok) host.invalidate_window(slot.context.window);
    }
    if (result != Result::Ok) {
        release_slot(slot);
        return result;
    }
    *out_instance = handle;
    return Result::Ok;
}

Result ApplicationManager::request_close(AppInstanceHandle handle) {
    InstanceSlot* slot = resolve(handle);
    if (!slot) return Result::InvalidHandle;
    if (slot->status == AppInstanceState::Closing) return Result::Busy;
    if (drawing) return Result::Busy;
    if (callback_depth) return enqueue(Operation::Close, handle);
    if (slot->status != AppInstanceState::Running) return Result::Busy;
    if (slot->descriptor->on_close_request) {
        CallbackGuard guard;
        ApplicationContext context = slot->context;
        if (!slot->descriptor->on_close_request(slot->app, context)) return Result::Busy;
    }
    release_slot(*slot);
    return Result::Ok;
}

Result ApplicationManager::activate(AppInstanceHandle handle) {
    InstanceSlot* slot = resolve(handle);
    if (!slot) return Result::InvalidHandle;
    if (drawing) return Result::Busy;
    if (callback_depth) return enqueue(Operation::Activate, handle);
    if (slot->status != AppInstanceState::Running) return Result::Busy;
    CallbackGuard guard;
    if (!host.is_visible(slot->context.window)) {
        const Result result = host.restore_window(slot->context.window);
        if (result != Result::Ok) return result;
    }
    const Result result = host.activate_window(slot->context.window);
    if (result == Result::Ok) host.invalidate_window(slot->context.window);
    return result;
}

Result ApplicationManager::minimize(AppInstanceHandle handle) {
    InstanceSlot* slot = resolve(handle);
    if (!slot) return Result::InvalidHandle;
    if (drawing) return Result::Busy;
    if (!slot->descriptor->minimizable) return Result::Unsupported;
    if (callback_depth) return enqueue(Operation::Minimize, handle);
    if (slot->status != AppInstanceState::Running) return Result::Busy;
    CallbackGuard guard;
    host.cancel_input(slot->context.window);
    return host.minimize_window(slot->context.window);
}

Result ApplicationManager::restore(AppInstanceHandle handle) {
    InstanceSlot* slot = resolve(handle);
    if (!slot) return Result::InvalidHandle;
    if (drawing) return Result::Busy;
    if (callback_depth) return enqueue(Operation::Restore, handle);
    if (slot->status != AppInstanceState::Running) return Result::Busy;
    CallbackGuard guard;
    const Result result = host.restore_window(slot->context.window);
    if (result == Result::Ok) host.invalidate_window(slot->context.window);
    return result;
}

Result ApplicationManager::dispatch(AppInstanceHandle handle, const AppEvent& event) {
    InstanceSlot* slot = resolve(handle);
    if (!slot || !event.window || event.window != slot->context.window) return Result::InvalidHandle;
    if (slot->status != AppInstanceState::Running || drawing) return Result::Busy;
    if (static_cast<uint32_t>(event.type) > static_cast<uint32_t>(AppEventType::MouseWheel))
        return Result::InvalidArgument;
    if (event.type == AppEventType::CloseRequest) return request_close(handle);
    const bool input = event.type == AppEventType::KeyDown ||
                       event.type == AppEventType::KeyUp ||
                       event.type == AppEventType::TextInput ||
                       event.type == AppEventType::MouseMove ||
                       event.type == AppEventType::MouseDown ||
                       event.type == AppEventType::MouseUp ||
                       event.type == AppEventType::ContextAction ||
                       event.type == AppEventType::MouseWheel;
    if (input && (callback_depth || !host.is_visible(event.window))) return Result::Busy;
    CallbackGuard guard;
    ApplicationContext context = slot->context;
    slot->descriptor->on_event(slot->app, context, event);
    return Result::Ok;
}

void ApplicationManager::draw(WindowHandle window, const DrawContext& context) {
    if (!window || context.window != window || callback_depth || drawing || flushing || !host_bound) return;
    for (uint32_t i = 0; i < InstanceCapacity; ++i) {
        InstanceSlot& slot = instances[i];
        if (slot.status != AppInstanceState::Running || slot.context.window != window ||
            !host.is_visible(window)) continue;
        drawing = true;
        {
            CallbackGuard guard;
            slot.descriptor->on_draw(slot.app, slot.context, context);
        }
        drawing = false;
        return;
    }
}

void ApplicationManager::update() {
    if (callback_depth || drawing || flushing) return;
    for (uint32_t i = 0; i < InstanceCapacity; ++i) {
        InstanceSlot& slot = instances[i];
        if (slot.status != AppInstanceState::Running || !slot.descriptor->on_update) continue;
        CallbackGuard guard;
        ApplicationContext context = slot.context;
        slot.descriptor->on_update(slot.app, context);
    }
}

void ApplicationManager::flush_pending() {
    if (callback_depth || drawing || flushing) return;
    flushing = true;
    // Process a bounded snapshot. New requests wait for the next safe boundary.
    const uint32_t budget = pending_count;
    for (uint32_t i = 0; i < budget; ++i) {
        const PendingOperation item = pending[pending_head];
        pending_head = (pending_head + 1u) % PendingCapacity;
        --pending_count;
        switch (item.operation) {
        case Operation::Launch: {
            AppInstanceHandle handle;
            launch(item.target, &handle);
            break;
        }
        case Operation::Close: request_close(item.target); break;
        case Operation::Activate: activate(item.target); break;
        case Operation::Minimize: minimize(item.target); break;
        case Operation::Restore: restore(item.target); break;
        }
    }
    flushing = false;
}

} // namespace YuanxiangOS
