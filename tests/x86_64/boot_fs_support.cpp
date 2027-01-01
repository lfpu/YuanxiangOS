#include "../../kernel/multiboot.h"
#include "../../kernel/memory/memory_init.h"
#include "../../kernel/memory/physical_memory.h"
#include "../../kernel/memory/virtual_memory.h"

// Standalone probe already performs PMM/VMM initialization explicitly.
// Supply the compatibility boot globals required by the production FS loader.
extern "C" {
uint32_t multiboot_info_ptr = 0;
uint32_t multiboot_boot_magic = 0;
}

namespace YuanxiangOS::Memory {
bool ready() {
    return PhysicalMemory::ready() && VirtualMemory::ready();
}
}
