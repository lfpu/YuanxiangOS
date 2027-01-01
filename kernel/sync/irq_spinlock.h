#ifndef YUANXIANGOS_SYNC_IRQ_SPINLOCK_H
#define YUANXIANGOS_SYNC_IRQ_SPINLOCK_H

#include "spinlock.h"
#include "../arch/x86/interrupt_state.h"

namespace YuanxiangOS::Sync {

// Disable local maskable interrupts before acquiring the shared lock.
// Release the lock before restoring the original interrupt state.
// Guards must remain on the acquiring CPU and unwind in reverse order.
// Neither NMI handlers nor blocking operations may use this guard.
class IrqSpinGuard {
public:
    explicit IrqSpinGuard(SpinLock& lock) noexcept
        : lock_(lock), flags_(X86::save_and_disable_interrupts()) {
        lock_.lock();
    }
    ~IrqSpinGuard() noexcept {
        lock_.unlock();
        X86::restore_interrupts(flags_);
    }
    IrqSpinGuard(const IrqSpinGuard&) = delete;
    IrqSpinGuard& operator=(const IrqSpinGuard&) = delete;
    IrqSpinGuard(IrqSpinGuard&&) = delete;
    IrqSpinGuard& operator=(IrqSpinGuard&&) = delete;
private:
    SpinLock& lock_;
    X86::InterruptFlags flags_;
};

}
#endif
