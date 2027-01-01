#include "boot_info.h"

namespace YuanxiangOS {
namespace Boot {
namespace {

struct __attribute__((packed)) Tag {
    uint32_t type;
    uint32_t size;
};
struct __attribute__((packed)) MemoryTag {
    Tag header;
    uint32_t entry_size;
    uint32_t entry_version;
};
struct __attribute__((packed)) MemoryEntry {
    uint64_t address;
    uint64_t length;
    uint32_t type;
    uint32_t reserved;
};
struct __attribute__((packed)) ModuleTag {
    Tag header;
    uint32_t start;
    uint32_t end;
};
struct __attribute__((packed)) FramebufferTag {
    Tag header;
    uint64_t address;
    uint32_t pitch;
    uint32_t width;
    uint32_t height;
    uint8_t bpp;
    uint8_t type;
    uint16_t reserved;
};
static_assert(sizeof(Tag) == 8, "MB2 tag layout");
static_assert(sizeof(MemoryEntry) == 24, "MB2 memory entry layout");
static_assert(sizeof(FramebufferTag) == 32, "MB2 framebuffer layout");

alignas(8) MultibootInfo normalized{};
alignas(8) MultibootMemoryMapEntry ranges[MaxMemoryRanges + 2]{};
MultibootModule modules[MaxModules]{};
char module_names[MaxModules][64]{};
uint8_t palette[256 * 3]{};
char command_line[1024] = {};
alignas(8) uint8_t rsdp_copy[4096] = {};
uint32_t rsdp_bytes = 0;
BootState current{};
bool initialized = false;
Mode selected_mode = Mode::Desktop;
const Tag* pending_framebuffer = nullptr;
bool legacy_bounds_captured = false;
uint16_t legacy_conventional_kib = 0;
uint16_t legacy_ebda_segment = 0;

void clear(void* ptr, uint32_t size) {
    auto* p = static_cast<volatile uint8_t*>(ptr);
    for (uint32_t i = 0; i < size; ++i) p[i] = 0;
}

bool low_pointer(const void* ptr, uint32_t& out) {
    const uintptr_t value = reinterpret_cast<uintptr_t>(ptr);
    if (!value || static_cast<uint64_t>(value) >= BootstrapAddressLimit) return false;
    out = static_cast<uint32_t>(value);
    return true;
}

bool copy_name(const char* text, uint32_t bytes, char* dest) {
    for (uint32_t i = 0; i < bytes && i < 64; ++i) {
        dest[i] = text[i];
        if (!text[i]) return i != 0;
    }
    return false;
}

bool valid_checksum(const uint8_t* data, uint32_t bytes) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i != bytes; ++i) sum = static_cast<uint8_t>(sum + data[i]);
    return sum == 0;
}

void parse_rsdp(const Tag* tag) {
    const uint32_t bytes = tag->size - sizeof(Tag);
    const auto* data = reinterpret_cast<const uint8_t*>(tag + 1);
    if (bytes < 20) return;
    constexpr char signature[] = "RSD PTR ";
    for (unsigned i = 0; i != 8; ++i) {
        if (data[i] != static_cast<uint8_t>(signature[i])) return;
    }
    if (!valid_checksum(data, 20)) return;
    uint32_t length = 20;
    if (tag->type == 15) {
        if (bytes < 36 || data[15] < 2) return;
        length = uint32_t(data[20]) | (uint32_t(data[21]) << 8) |
                 (uint32_t(data[22]) << 16) | (uint32_t(data[23]) << 24);
        if (length < 36 || length > bytes || length > sizeof(rsdp_copy)) return;
        if (!valid_checksum(data, length)) return;
    } else if (rsdp_bytes >= 36) {
        return;
    }
    for (uint32_t i = 0; i != length; ++i) rsdp_copy[i] = data[i];
    rsdp_bytes = length;
}
bool parse_command_line(const Tag* tag) {
    if (tag->size <= sizeof(Tag)) return false;
    const uint32_t bytes = tag->size - sizeof(Tag);
    if (bytes > sizeof(command_line)) return false;
    const auto* text = reinterpret_cast<const char*>(tag + 1);
    for (uint32_t i = 0; i < bytes; ++i) {
        command_line[i] = text[i];
        if (text[i] != '\0') continue;
        uint32_t address = 0;
        if (!low_pointer(command_line, address)) return false;
        normalized.cmdline = address;
        normalized.flags |= 1u << 2;
        return true;
    }
    return false;
}
bool parse_memory(const Tag* tag) {
    if (tag->size < sizeof(MemoryTag)) return false;
    const auto* m = reinterpret_cast<const MemoryTag*>(tag);
    if (m->entry_size < sizeof(MemoryEntry) || m->entry_version != 0) return false;
    const uint32_t bytes = tag->size - sizeof(MemoryTag);
    if (!bytes || bytes % m->entry_size) return false;
    const uint32_t count = bytes / m->entry_size;
    if (count > MaxMemoryRanges) return false;
    const auto* base = reinterpret_cast<const uint8_t*>(m) + sizeof(MemoryTag);
    for (uint32_t i = 0; i < count; ++i) {
        const auto* e = reinterpret_cast<const MemoryEntry*>(base + i * m->entry_size);
        if (e->length > UINT64_MAX - e->address) return false;
        ranges[i].size = 20;
        ranges[i].address = e->address;
        ranges[i].length = e->length;
        ranges[i].type = e->type;
    }
    current.memory_ranges = count;
    return true;
}

bool parse_module(const Tag* tag) {
    if (tag->size <= sizeof(ModuleTag) || current.modules >= MaxModules) return false;
    const auto* m = reinterpret_cast<const ModuleTag*>(tag);
    if (!m->start || m->end <= m->start) return false;
    const uint32_t i = current.modules;
    if (!copy_name(reinterpret_cast<const char*>(m + 1), tag->size - sizeof(ModuleTag), module_names[i])) return false;
    modules[i].start = m->start;
    modules[i].end = m->end;
    modules[i].reserved = 0;
    uint32_t name_address;
    if (!low_pointer(module_names[i], name_address)) return false;
    modules[i].string = name_address;
    ++current.modules;
    return true;
}

bool parse_framebuffer(const Tag* tag) {
    if (tag->size < sizeof(FramebufferTag)) return false;
    const auto* f = reinterpret_cast<const FramebufferTag*>(tag);
    if (!f->address || !f->pitch || !f->width || !f->height) return false;
    if (f->bpp != 8 && f->bpp != 15 && f->bpp != 16 && f->bpp != 24 && f->bpp != 32) return false;
    const uint64_t row = static_cast<uint64_t>(f->width) * ((f->bpp + 7u) / 8u);
    const uint64_t bytes = static_cast<uint64_t>(f->pitch) * f->height;
    if (row > f->pitch || bytes > UINT64_MAX - f->address) return false;
    // Initial bootstrap maps only the first four GiB. Reject rather than truncate.
    if (f->address >= BootstrapAddressLimit || bytes > BootstrapAddressLimit - f->address) return false;
    const auto* extra = reinterpret_cast<const uint8_t*>(f + 1);
    if (f->type == 1) {
        if (tag->size < sizeof(FramebufferTag) + 6 || f->bpp == 8) return false;
        uint64_t used = 0;
        for (uint32_t i = 0; i < 6; i += 2) {
            const uint32_t pos = extra[i];
            const uint32_t bits = extra[i + 1];
            if (!bits || bits > 8 || pos + bits > f->bpp) return false;
            const uint64_t mask = ((1ULL << bits) - 1ULL) << pos;
            if (used & mask) return false;
            used |= mask;
        }
        normalized.color_info.rgb.red_position = extra[0];
        normalized.color_info.rgb.red_mask_size = extra[1];
        normalized.color_info.rgb.green_position = extra[2];
        normalized.color_info.rgb.green_mask_size = extra[3];
        normalized.color_info.rgb.blue_position = extra[4];
        normalized.color_info.rgb.blue_mask_size = extra[5];
    } else if (f->type == 0) {
        if (f->bpp != 8 || tag->size < sizeof(FramebufferTag) + 2) return false;
        const uint32_t count = static_cast<uint32_t>(extra[0]) | (static_cast<uint32_t>(extra[1]) << 8);
        if (!count || count > 256 || tag->size - sizeof(FramebufferTag) - 2 < count * 3u) return false;
        for (uint32_t i = 0; i < count * 3u; ++i) palette[i] = extra[2 + i];
        uint32_t address;
        if (!low_pointer(palette, address)) return false;
        normalized.color_info.indexed.palette_addr = address;
        normalized.color_info.indexed.palette_num_colors = static_cast<uint16_t>(count);
    } else {
        return false;
    }
    normalized.framebuffer_addr = f->address;
    normalized.framebuffer_pitch = f->pitch;
    normalized.framebuffer_width = f->width;
    normalized.framebuffer_height = f->height;
    normalized.framebuffer_bpp = f->bpp;
    normalized.framebuffer_type = f->type;
    normalized.flags |= MultibootFramebufferFlag;
    current.framebuffer_available = true;
    return true;
}

}

bool normalize(uint32_t magic, uintptr_t address) {
    if (initialized) return false;
    if (magic != Multiboot2Magic || !address || (address & 7u) ||
        static_cast<uint64_t>(address) > BootstrapAddressLimit - 8) return false;
    const auto* header = reinterpret_cast<const uint32_t*>(address);
    const uint32_t total = header[0];
    if (header[1] || total < 16 || total > MaxBootInfoBytes || (total & 7u) ||
        total > BootstrapAddressLimit - address) return false;
    clear(&normalized, sizeof(normalized));
    clear(&current, sizeof(current));
    rsdp_bytes = 0;
    selected_mode = Mode::Desktop;
    pending_framebuffer = nullptr;
    current.raw_address = address;
    current.raw_size = total;
    bool memory_seen = false, framebuffer_seen = false, end_seen = false;
    for (uint32_t offset = 8; offset < total;) {
        if (total - offset < sizeof(Tag)) return false;
        const auto* tag = reinterpret_cast<const Tag*>(address + offset);
        if (tag->size < sizeof(Tag) || tag->size > total - offset) return false;
        const uint32_t aligned = (tag->size + 7u) & ~7u;
        if (aligned > total - offset) return false;
        switch (tag->type) {
            case 0:
                if (tag->size != 8 || offset + 8 != total) return false;
                end_seen = true;
                break;
            case 1:
                if ((normalized.flags & (1u << 2)) || !parse_command_line(tag)) return false;
                break;
            case 3:
                if (!parse_module(tag)) return false;
                break;
            case 6:
                if (memory_seen || !parse_memory(tag)) return false;
                memory_seen = true;
                break;
            case 8:
                if (framebuffer_seen) return false;
                framebuffer_seen = true;
                // Defer optional display interpretation until the complete
                // command line has been validated, regardless of MB2 tag order.
                pending_framebuffer = tag;
                break;
            case 11:
            case 12:
                if (tag->size < (tag->type == 11 ? 12u : 16u) || current.firmware_bits) return false;
                current.firmware_bits = tag->type == 11 ? 32u : 64u;
                break;
            case 14:
            case 15:
                // ACPI is optional. Invalid ACPI data must not prevent boot.
                parse_rsdp(tag);
                break;
            case 18:
                current.boot_services_active = true;
                break;
            default:
                break;
        }
        offset += aligned;
        if (end_seen) break;
    }
    if (!memory_seen || !end_seen || current.boot_services_active) return false;
    selected_mode = parse_mode((normalized.flags & (1u << 2)) ? command_line : nullptr);
    if (selected_mode == Mode::Invalid) return false;
    if (pending_framebuffer && pending_framebuffer->size < sizeof(FramebufferTag)) return false;
    if (pending_framebuffer) {
        // Even in Headless mode, preserve a valid framebuffer reservation.
        // Unsupported display formats are not a Headless boot prerequisite.
        const bool supported = parse_framebuffer(pending_framebuffer);
        if (!supported) {
            if (selected_mode == Mode::Desktop) return false;
            // Reserve unsupported display memory independently of graphics
            // mappings, so the physical allocator cannot reuse that region.
            const auto* fb = reinterpret_cast<const FramebufferTag*>(pending_framebuffer);
            const uint64_t bytes = static_cast<uint64_t>(fb->pitch) * fb->height;
            if (!fb->address || !bytes || bytes > UINT64_MAX - fb->address) return false;
            auto& reservation = ranges[current.memory_ranges++];
            reservation.size = 20;
            reservation.address = fb->address;
            reservation.length = bytes;
            reservation.type = 2;
        }
    }
    pending_framebuffer = nullptr;
    // Reserve the complete original boot info through a final non-available map entry.
    auto& raw = ranges[current.memory_ranges];
    raw.size = 20;
    raw.address = address;
    raw.length = total;
    raw.type = 2;
    uint32_t map_address;
    if (!low_pointer(ranges, map_address)) return false;
    normalized.mmap_addr = map_address;
    normalized.mmap_length = (current.memory_ranges + 1u) * sizeof(MultibootMemoryMapEntry);
    normalized.flags |= MultibootMemoryMapFlag;
    if (current.modules) {
        uint32_t modules_address;
        if (!low_pointer(modules, modules_address)) return false;
        normalized.mods_addr = modules_address;
        normalized.mods_count = current.modules;
        normalized.flags |= MultibootModulesFlag;
    }
    initialized = true;
    return true;
}

bool capture_legacy_memory_bounds() {
    if (!initialized || current.boot_services_active) return false;
    if (legacy_bounds_captured) return true;
    // Restrict physical BDA access to the legacy BIOS boot path. UEFI
    // does not guarantee that legacy BDA contents describe usable RAM.
    if (current.firmware_bits != 0) return false;
    uint8_t ebda_low, ebda_high, memory_low, memory_high;
    const uintptr_t ebda_address = 0x40e;
    const uintptr_t memory_address = 0x413;
    asm volatile("movb (%4), %0; movb 1(%4), %1; movb (%5), %2; movb 1(%5), %3"
        : "=&q"(ebda_low), "=&q"(ebda_high), "=&q"(memory_low), "=&q"(memory_high)
        : "r"(ebda_address), "r"(memory_address) : "memory");
    legacy_ebda_segment = uint16_t(ebda_low) | (uint16_t(ebda_high) << 8);
    legacy_conventional_kib = uint16_t(memory_low) | (uint16_t(memory_high) << 8);
    legacy_bounds_captured = true;
    return true;
}

bool legacy_memory_bounds(uint16_t& conventional_kib, uint16_t& ebda_segment) {
    conventional_kib = legacy_bounds_captured ? legacy_conventional_kib : 0;
    ebda_segment = legacy_bounds_captured ? legacy_ebda_segment : 0;
    return legacy_bounds_captured;
}

const MultibootInfo* info() { return initialized ? &normalized : nullptr; }
const BootState& state() { return current; }
Mode mode() { return selected_mode; }
const uint8_t* acpi_rsdp(uint32_t& bytes) {
    bytes = initialized ? rsdp_bytes : 0;
    return bytes ? rsdp_copy : nullptr;
}

}
}
