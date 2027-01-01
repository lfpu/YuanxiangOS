#include "../../kernel/platform/network_irq_mode.h"
#include <assert.h>

using namespace YuanxiangOS::Platform;

int main() {
    assert(parse_network_irq_mode(nullptr) == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("") == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("yuanxiangos.mode=headless") == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("yuanxiangos.netirq=poll") == NetworkIrqMode::Poll);
    assert(parse_network_irq_mode("yuanxiangos.netirq=intx") == NetworkIrqMode::Intx);
    assert(parse_network_irq_mode(" yuanxiangos.mode=headless\tyuanxiangos.netirq=intx ") == NetworkIrqMode::Intx);
    assert(parse_network_irq_mode("yuanxiangos.netirq=msix") == NetworkIrqMode::Msix);
    assert(parse_network_irq_mode("yuanxiangos.mode=headless yuanxiangos.netirq=msix") == NetworkIrqMode::Msix);
    assert(parse_network_irq_mode("yuanxiangos.netirq=msix1") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("yuanxiangos.netirq=msix yuanxiangos.netirq=poll") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("yuanxiangos.netirq=msi") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("yuanxiangos.netirq=") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("yuanxiangos.netirq=intx1") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("yuanxiangos.netirq=intx yuanxiangos.netirq=poll") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("yuanxiangos.netirq=intx yuanxiangos.netirq=intx") == NetworkIrqMode::Invalid);
    assert(parse_network_irq_mode("other.yuanxiangos.netirq=intx") == NetworkIrqMode::Poll);
    return 0;
}
