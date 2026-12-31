#include "../../kernel/platform/irq_mode.h"
#include <assert.h>
using GraphOS::Platform::parse_irq_mode;
using GraphOS::Platform::IrqMode;

int main() {
    assert(parse_irq_mode(nullptr) == IrqMode::Pic);
    assert(parse_irq_mode("") == IrqMode::Pic);
    assert(parse_irq_mode("graphos.mode=headless") == IrqMode::Pic);
    assert(parse_irq_mode("graphos.irq=pic") == IrqMode::Pic);
    assert(parse_irq_mode("graphos.irq=apic") == IrqMode::Apic);
    assert(parse_irq_mode("graphos.mode=headless\tgraphos.irq=apic\r\n") == IrqMode::Apic);
    assert(parse_irq_mode("graphos.irq=apic graphos.irq=pic") == IrqMode::Invalid);
    assert(parse_irq_mode("graphos.irq=apic graphos.irq=apic") == IrqMode::Invalid);
    assert(parse_irq_mode("graphos.irq=x2apic") == IrqMode::Invalid);
    assert(parse_irq_mode("graphos.irq") == IrqMode::Invalid);
    assert(parse_irq_mode("graphos.irq=") == IrqMode::Invalid);
    assert(parse_irq_mode("graphos.irq_extra=apic") == IrqMode::Pic);
    assert(parse_irq_mode("other=graphos.irq=apic") == IrqMode::Pic);
    return 0;
}
