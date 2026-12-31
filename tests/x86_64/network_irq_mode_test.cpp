#include "../../kernel/platform/network_irq_mode.h"
#include <assert.h>

using namespace GraphOS::Platform;

int main() {
    assert(parse_network_irq_mode(nullptr) == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("") == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("graphos.mode=headless") == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("graphos.netirq=poll") == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("graphos.netirq=intx") == NetworkIrqMode::Intx);
    assert(parse_network_irq_mode(" graphos.mode=headless\tgraphos.netirq=intx ") == NetworkIrqMode::Intx);
    assert(parse_network_irq_mode("graphos.netirq=msix") == NetworkIrqMode::Msix);
    assert(parse_network_irq_mode("graphos.mode=headless graphos.netirq=msix") == NetworkIrqMode::Msix);
    assert(parse_network_irq_mode("graphos.netirq=msix1") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("graphos.netirq=msix graphos.netirq=poll") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("graphos.netirq=msi") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("graphos.netirq=") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("graphos.netirq=intx1") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("graphos.netirq=intx graphos.netirq=poll") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("graphos.netirq=intx graphos.netirq=intx") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("other.graphos.netirq=intx") == NetworkIrqMode::Poll);
    return 0;
}
