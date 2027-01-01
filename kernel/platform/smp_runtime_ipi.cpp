#include "smp_runtime_ipi.h"

extern "C" void smp_runtime_interrupt_dispatch64(uint32_t vector) {
    YuanxiangOS::Platform::SmpFixture::IpiAcceptance::dispatch(vector);
}
