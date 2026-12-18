// kernel/multiboot.h
#ifndef MULTIBOOT_H
#define MULTIBOOT_H

#include <stdint.h>

constexpr uint32_t MultibootBootMagic = 0x2BADB002u;
constexpr uint32_t MultibootMemoryMapFlag = 1u << 6;
constexpr uint32_t MultibootModulesFlag = 1u << 3;
constexpr uint32_t MultibootFramebufferFlag = 1u << 12;

struct MultibootMemoryMapEntry {
    uint32_t size;
    uint64_t address;
    uint64_t length;
    uint32_t type;
} __attribute__((packed));

struct MultibootModule {
    uint32_t start;
    uint32_t end;
    uint32_t string;
    uint32_t reserved;
} __attribute__((packed));

static_assert(sizeof(MultibootMemoryMapEntry) == 24, "Multiboot memory map entry size");
static_assert(sizeof(MultibootModule) == 16, "Multiboot module descriptor size");
struct MultibootInfo {
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length;
    uint32_t mmap_addr;
    uint32_t drives_length;
    uint32_t drives_addr;
    uint32_t config_table;
    uint32_t boot_loader_name;
    uint32_t apm_table;
    // VBE
    uint32_t vbe_control_info;
    uint32_t vbe_mode_info;
    uint16_t vbe_mode;
    uint16_t vbe_interface_seg;
    uint16_t vbe_interface_off;
    uint16_t vbe_interface_len;
    // Framebuffer
    uint64_t framebuffer_addr;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t  framebuffer_bpp;
    uint8_t framebuffer_type;
    // GRUB Multiboot 1 framebuffer colour-info union is aligned to 4 bytes.
    uint16_t framebuffer_reserved;
    union {
        struct {
            uint32_t palette_addr;
            uint16_t palette_num_colors;
        } __attribute__((packed)) indexed;
        struct {
            uint8_t red_position;
            uint8_t red_mask_size;
            uint8_t green_position;
            uint8_t green_mask_size;
            uint8_t blue_position;
            uint8_t blue_mask_size;
        } __attribute__((packed)) rgb;
    } __attribute__((packed)) color_info;
} __attribute__((packed));
static_assert(__builtin_offsetof(MultibootInfo, framebuffer_addr)==88,"Multiboot framebuffer address offset");
static_assert(__builtin_offsetof(MultibootInfo, color_info)==112,"GRUB framebuffer colour information offset");

// ★ 汇编中定义的全局变量
extern "C" {
    extern uint32_t multiboot_info_ptr;
extern uint32_t multiboot_boot_magic;
}

#endif