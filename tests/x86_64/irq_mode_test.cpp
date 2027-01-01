#include "../../kernel/platform/irq_mode.h"
#include <assert.h>
using YuanxiangOS::Platform::parse_irq_mode;
using YuanxiangOS::Platform::IrqMode;

int main() {
    assert(parse_irq_mode(nullptr) == IrqMode::Pic);
    assert(parse_irq_mode("") == IrqMode::Pic);
    assert(parse_irq_mode("yuanxiangos.mode=headless") == IrqMode::Pic);
    assert(parse_irq_mode("yuanxiangos.irq=pic") == IrqMode::Pic);
    assert(parse_irq_mode("yuanxiangos.irq=apic") == IrqMode::Apic);
    assert(parse_irq_mode("yuanxiangos.mode=headless\tyuanxiangos.irq=apic\r\n") == IrqMode::Apic);
    assert(parse_irq_mode("yuanxiangos.irq=apic yuanxiangos.irq=pic") == IrqMode::Invalid);
    assert(parse_irq_mode("yuanxiangos.irq=apic yuanxiangos.irq=apic") == IrqMode::Invalid);
    assert(parse_irq_mode("yuanxiangos.irq=x2apic") == IrqMode::Invalid);
    assert(parse_irq_mode("yuanxiangos.irq") == IrqMode::Invalid);
    assert(parse_irq_mode("yuanxiangos.irq=") == IrqMode::Invalid);
    assert(parse_irq_mode("yuanxiangos.irq_extra=apic") == IrqMode::Pic);
    assert(parse_irq_mode("other=yuanxiangos.irq=apic") == IrqMode::Pic);
    return 0;
}
