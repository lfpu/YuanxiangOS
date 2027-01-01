#ifndef YUANXIANGOS_X86_GDT_H
#define YUANXIANGOS_X86_GDT_H

#include <stdint.h>

namespace YuanxiangOS {
namespace X86 {

constexpr uint16_t KernelCodeSelector = 0x08;
constexpr uint16_t KernelDataSelector = 0x10;
constexpr uint16_t UserCodeSelector = 0x1B;
constexpr uint16_t UserDataSelector = 0x23;
constexpr uint16_t TssSelector = 0x28;

class GDT {
public:
    static bool initialize(uintptr_t kernel_stack_top);
    static void set_kernel_stack(uintptr_t stack_top);
    static bool self_test();
};

}
}

#endif
