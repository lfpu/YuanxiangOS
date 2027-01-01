#include "smp_user_fixture.h"
#include "smp_user_migration_fixture.h"
#include "smp_user_preempt_fixture.h"
#include "smp_user_fpu_preempt_fixture.h"
#include "../process/smp_restricted_dispatch64.h"

extern "C" uintptr_t ap_user_dispatch64(const YuanxiangOS::X86::InterruptFrame64* frame) {
    namespace H = YuanxiangOS::Platform::SmpFixture::UserAcceptance;
    namespace M = YuanxiangOS::Platform::SmpFixture::UserMigrationAcceptance;
    const auto identity=YuanxiangOS::Platform::CpuLocal::current_identity();
    if (!identity.valid) return 0;
    for (uint32_t id=1;id<M::participants;++id) {
        if (H::cpus[id].apic_id!=identity.id) continue;
        namespace D = YuanxiangOS::Process::RestrictedDispatch64;
        if (D::active(id)) return D::dispatch(id,frame);
        namespace P = YuanxiangOS::Platform::SmpFixture::UserPreemptAcceptance;
        namespace F = YuanxiangOS::Platform::SmpFixture::UserFpuPreemptAcceptance;
        if (F::cpus[id].active) {
            const auto result=F::dispatch(id,frame);
            if (!result) F::failed.store_release(1);
            return result;
        }
        if (P::cpus[id].active) {
            const auto result=P::dispatch(id,frame);
            if (!result) P::failed.store_release(1);
            return result;
        }
        if (M::cpus[id].active) {
            const auto result=M::dispatch(id,frame);
            if (!result) M::failed.store_release(1);
            return result;
        }
        break;
    }
    return H::dispatch(frame);
}
