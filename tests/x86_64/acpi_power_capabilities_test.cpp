#include "../../kernel/boot/acpi_power_capabilities.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace YuanxiangOS::Boot::ACPI;
constexpr uint64_t Base=0x1000;
struct Fixture { uint8_t data[116]{}; bool deny=false; };
bool read(void* context,uint64_t address,void* output,uint32_t size) {
    auto& f=*static_cast<Fixture*>(context);
    if(f.deny || address<Base || address-Base>sizeof(f.data) || size>sizeof(f.data)-(address-Base)) return false;
    std::memcpy(output,f.data+(address-Base),size);
    return true;
}
void checksum(Fixture& f) {
    f.data[9]=0;
    uint8_t sum=0;
    for(auto byte:f.data) sum+=byte;
    f.data[9]=uint8_t(0u-sum);
}
int main() {
    Fixture f{};
    std::memcpy(f.data,"FACP",4);
    f.data[4]=116;
    f.data[8]=6;
    f.data[96]=100;
    f.data[98]=0xe8;
    f.data[99]=3;
    f.data[112]=4;
    f.data[114]=0x30;
    checksum(f);
    Table table{};
    PowerCapabilities power{};
    assert(validate_table(read,&f,Base,table));
    assert(discover_power(table,read,&f,power));
    assert(power.valid && power.hardware_reduced && power.low_power_s0_idle && power.processor_c1);
    assert(power.c2_latency_us==100 && power.c3_latency_us==1000);
    std::puts("Valid FADT metadata PASS");
    ++f.data[9];
    assert(!discover_power(table,read,&f,power) && !power.valid);
    checksum(f);
    std::puts("Corrupt checksum rejected PASS");
    --table.length;
    assert(!discover_power(table,read,&f,power));
    ++table.length;
    f.deny=true;
    assert(!discover_power(table,read,&f,power));
    std::puts("Length mismatch and inaccessible memory rejected PASS");
}
