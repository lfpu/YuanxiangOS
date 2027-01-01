#ifndef YUANXIANGOS_STARTUP_VIEW_H
#define YUANXIANGOS_STARTUP_VIEW_H

#include "startup.h"
#include "user_manifest.h"

namespace YuanxiangOS::UserABI {

// Read-only view of a kernel-provided, mapped startup image.
// This validates structure and bounds, not arbitrary pointer accessibility.
class StartupView {
    const StartupContext* context_ = nullptr;

    bool inside(uint64_t address, uint32_t bytes) const {
        const uint64_t base = reinterpret_cast<uintptr_t>(context_);
        return address >= base && address - base >= sizeof(StartupContext) &&
               address - base <= context_->total_bytes &&
               bytes <= context_->total_bytes - (address - base);
    }

    const char* string_at(uint64_t address, uint32_t capacity) const {
        for (uint32_t i = 0; i < capacity; ++i) {
            if (address > UINT64_MAX - i || !inside(address + i, 1)) return nullptr;
            if (!*reinterpret_cast<const char*>(address + i))
                return reinterpret_cast<const char*>(address);
        }
        return nullptr;
    }

    bool vector_valid(uint64_t address, uint32_t count) const {
        if ((address & 7u) || !inside(address, (count + 1) * sizeof(uint64_t))) return false;
        const auto* entries = reinterpret_cast<const uint64_t*>(address);
        if (entries[count]) return false;
        for (uint32_t i = 0; i < count; ++i)
            if (!string_at(entries[i], StartupStringCapacity)) return false;
        return true;
    }

public:
    bool bind(const StartupContext* context, uint32_t mapped_bytes, uint32_t app_id, uint32_t modes) {
        context_ = nullptr;
        const uint64_t base = reinterpret_cast<uintptr_t>(context);
        if (!context || (base & 7u) || mapped_bytes < sizeof(StartupContext) ||
            base > UINT64_MAX - mapped_bytes) return false;
        if (context->magic != StartupMagic || context->version != StartupVersion ||
            context->struct_size != sizeof(StartupContext) || context->reserved ||
            context->total_bytes < sizeof(StartupContext) || context->total_bytes > StartupMaxBytes ||
            context->total_bytes > mapped_bytes || context->app_id != app_id ||
            !context->argc || context->argc > StartupMaxArguments || context->envc > StartupMaxEnvironment) return false;
        const uint32_t mode = context->execution_mode;
        constexpr uint32_t known = GuiMode | CliMode | ServiceMode | InternalMode | DiagnosticMode;
        if (!mode || (mode & (mode - 1)) || !(mode & known) || !(mode & modes)) return false;
        context_ = context;
        if (!vector_valid(context->argv, context->argc) || !vector_valid(context->envp, context->envc)) {
            context_ = nullptr;
            return false;
        }
        const char* path = string_at(context->cwd, StartupPathCapacity);
        if (!path || path[0] != '/') {
            context_ = nullptr;
            return false;
        }
        return true;
    }

    bool valid() const { return context_ != nullptr; }
    uint32_t mode() const { return valid() ? context_->execution_mode : 0; }
    uint32_t argc() const { return valid() ? context_->argc : 0; }
    uint32_t envc() const { return valid() ? context_->envc : 0; }
    const StartupContext* context() const { return context_; }
    const char* argument(uint32_t index) const {
        if (index >= argc()) return nullptr;
        return string_at(reinterpret_cast<const uint64_t*>(context_->argv)[index], StartupStringCapacity);
    }
    const char* environment(uint32_t index) const {
        if (index >= envc()) return nullptr;
        return string_at(reinterpret_cast<const uint64_t*>(context_->envp)[index], StartupStringCapacity);
    }
    const char* cwd() const {
        return valid() ? string_at(context_->cwd, StartupPathCapacity) : nullptr;
    }
};

}
#endif
