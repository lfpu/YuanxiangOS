#include "elf_loader.h"
#include "elf64.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS {
namespace Loader {
namespace {

using namespace ELF64;
using Memory::PhysicalMemory;
using Memory::PageSize;

struct LoadPlan {
    uint32_t base;
    uint32_t size;
    uint32_t entry;
    uint32_t count;
    ProgramHeader segments[MaxLoadSegments];
    ProgramHeader dynamic;
    bool has_dynamic;
};

bool file_range(uint64_t offset, uint64_t length, uint64_t size) {
    return offset <= size && length <= size - offset;
}

bool power_of_two(uint64_t value) {
    return value && !(value & (value - 1u));
}

bool overlaps(uint64_t a, uint64_t alen, uint64_t b, uint64_t blen) {
    if (!alen || !blen) return false;
    return a <= b ? b - a < alen : a - b < blen;
}

bool virtual_contains(const LoadPlan& plan, uint64_t address, uint64_t length,
                      uint32_t flags, bool file_backed = false) {
    if (!length) return false;
    for (uint32_t i = 0; i < plan.count; ++i) {
        const ProgramHeader& p = plan.segments[i];
        if ((p.flags & flags) != flags || address < p.vaddr) continue;
        const uint64_t length_limit = file_backed ? p.filesz : p.memsz;
        const uint64_t offset = address - p.vaddr;
        if (offset <= length_limit && length <= length_limit - offset) return true;
    }
    return false;
}

Result make_plan(const void* data, uint32_t size, LoadPlan& plan) {
    if (!data || size < sizeof(Header) || size > MaxImageBytes) return Result::InvalidArgument;
    const auto* bytes = static_cast<const uint8_t*>(data);
    const auto& h = *reinterpret_cast<const Header*>(bytes);
    if (h.ident[0] != 0x7F || h.ident[1] != 'E' || h.ident[2] != 'L' || h.ident[3] != 'F')
        return Result::InvalidArgument;
    if (h.ident[4] != Class64 || h.ident[5] != LittleEndian ||
        h.ident[6] != CurrentVersion || h.version != CurrentVersion ||
        h.type != DynamicObject || h.machine != MachineX86_64 || h.flags != 0)
        return Result::Unsupported;
    if (h.ehsize != sizeof(Header) || h.phentsize != sizeof(ProgramHeader) ||
        !h.phnum || h.phnum > MaxProgramHeaders || h.phoff < sizeof(Header) ||
        !file_range(h.phoff, h.phnum * sizeof(ProgramHeader), size))
        return Result::InvalidArgument;

    plan = {};
    uint64_t low = 0x100000000ULL;
    uint64_t high = 0;
    for (uint32_t i = 0; i < h.phnum; ++i) {
        const auto& p = *reinterpret_cast<const ProgramHeader*>(bytes + h.phoff + i * sizeof(ProgramHeader));
        if (p.type == ProgramInterpreter || p.type == ProgramTLS) return Result::Unsupported;
        if (p.type == ProgramGNUStack && (p.flags & FlagExecute)) return Result::Unsupported;
        if (p.type == ProgramDynamic) {
            if (plan.has_dynamic || p.vaddr > MaxImageBytes || p.memsz > MaxImageBytes - p.vaddr || !p.filesz || p.filesz > p.memsz ||
                p.filesz % sizeof(DynamicEntry) || !file_range(p.offset, p.filesz, size))
                return Result::InvalidArgument;
            plan.dynamic = p;
            plan.has_dynamic = true;
        }
        if (p.type != ProgramLoad) continue;
        if (!p.memsz || p.filesz > p.memsz || !file_range(p.offset, p.filesz, size))
            return Result::InvalidArgument;
        if (p.flags & ~(FlagRead | FlagWrite | FlagExecute)) return Result::Unsupported;
        if ((p.flags & (FlagWrite | FlagExecute)) == (FlagWrite | FlagExecute))
            return Result::Unsupported;
        if (p.align > 1 && (!power_of_two(p.align) || p.align > PageSize ||
            ((p.vaddr ^ p.offset) & (p.align - 1u)))) return Result::Unsupported;
        if (plan.count >= MaxLoadSegments) return Result::CapacityExceeded;
        // Trusted modules retain the existing bounded 4 MiB relative image profile.
        // Validate complete ELF64 values before addition or narrowing.
        if (p.vaddr > MaxImageBytes || p.memsz > MaxImageBytes - p.vaddr)
            return Result::CapacityExceeded;
        const uint64_t end = p.vaddr + p.memsz;
        for (uint32_t j = 0; j < plan.count; ++j) {
            const ProgramHeader& previous = plan.segments[j];
            if (overlaps(p.vaddr, p.memsz, previous.vaddr, previous.memsz))
                return Result::InvalidArgument;
            const uint32_t first_page = p.vaddr & ~(PageSize - 1u);
            const uint32_t last_page = static_cast<uint32_t>((end + PageSize - 1u) & ~static_cast<uint64_t>(PageSize - 1u));
            const uint32_t other_first = previous.vaddr & ~(PageSize - 1u);
            const uint32_t other_last = (previous.vaddr + previous.memsz + PageSize - 1u) & ~(PageSize - 1u);
            if (overlaps(first_page, last_page - first_page, other_first, other_last - other_first) &&
                (((p.flags | previous.flags) & (FlagExecute | FlagWrite)) == (FlagExecute | FlagWrite)))
                return Result::Unsupported;
        }
        plan.segments[plan.count++] = p;
        if (p.vaddr < low) low = p.vaddr;
        if (end > high) high = end;
    }

    if (!plan.count) return Result::InvalidArgument;
    low &= ~static_cast<uint64_t>(PageSize - 1u);
    high = (high + PageSize - 1u) & ~static_cast<uint64_t>(PageSize - 1u);
    if (high <= low || high - low > MaxImageBytes) return Result::CapacityExceeded;
    plan.base = static_cast<uint32_t>(low);
    plan.size = static_cast<uint32_t>(high - low);
    if (!virtual_contains(plan, h.entry, 1, FlagExecute, true)) return Result::InvalidArgument;
    plan.entry = static_cast<uint32_t>(h.entry);
    if (plan.has_dynamic) {
        if (!virtual_contains(plan, plan.dynamic.vaddr, plan.dynamic.filesz, FlagRead, true))
            return Result::InvalidArgument;
        bool matched = false;
        for (uint32_t i = 0; i < plan.count; ++i) {
            const auto& p = plan.segments[i];
            if (plan.dynamic.vaddr < p.vaddr) continue;
            const uint64_t delta = plan.dynamic.vaddr - p.vaddr;
            if (delta <= p.filesz && plan.dynamic.filesz <= p.filesz - delta &&
                plan.dynamic.offset == p.offset + delta) matched = true;
        }
        if (!matched) return Result::InvalidArgument;
    }
    return Result::Ok;
}

const uint8_t* file_address(const uint8_t* bytes, const LoadPlan& plan,
                            uint64_t address, uint64_t length) {
    if (!length) return nullptr;
    for (uint32_t i = 0; i < plan.count; ++i) {
        const auto& p = plan.segments[i];
        if (address < p.vaddr) continue;
        const uint64_t delta = address - p.vaddr;
        if (delta <= p.filesz && length <= p.filesz - delta)
            return bytes + p.offset + delta;
    }
    return nullptr;
}

struct RelocationPlan {
    uint64_t address;
    uint64_t bytes;
    uint64_t entry_size;
};

Result plan_relocations(const uint8_t* bytes, const LoadPlan& plan, RelocationPlan& rel) {
    rel = {};
    if (!plan.has_dynamic) return Result::Ok;
    bool terminated = false;
    bool has_address = false, has_size = false, has_entry = false;
    const uint32_t count = plan.dynamic.filesz / sizeof(DynamicEntry);
    const auto* entries = reinterpret_cast<const DynamicEntry*>(bytes + plan.dynamic.offset);
    for (uint32_t i = 0; i < count; ++i) {
        const auto& d = entries[i];
        if (d.tag == DT_Null) {
            terminated = true;
            break;
        }
        switch (d.tag) {
            case DT_Rela:
                if (has_address) return Result::InvalidArgument;
                rel.address = d.value;
                has_address = true;
                break;
            case DT_RelaSize:
                if (has_size) return Result::InvalidArgument;
                rel.bytes = d.value;
                has_size = true;
                break;
            case DT_RelaEntry:
                if (has_entry) return Result::InvalidArgument;
                rel.entry_size = d.value;
                has_entry = true;
                break;
            case DT_Hash:
            case DT_StringTable:
            case DT_SymbolTable:
            case DT_StringSize:
                break;
            case DT_SymbolEntry:
                if (d.value != 24u) return Result::Unsupported;
                break;
            case DT_Symbolic:
                break;
            case DT_Flags:
                // DF_SYMBOLIC is allowed. Text relocation and TLS are not.
                if (d.value & ~2ULL) return Result::Unsupported;
                break;
            case 0x6FFFFFF9: // DT_RELACOUNT: optional optimization hint.
                break;
            default:
                return Result::Unsupported;
        }
    }
    if (!terminated) return Result::InvalidArgument;
    if (!has_address && !has_size && !has_entry) return Result::Ok;
    if (!has_address || !has_size || !has_entry || rel.entry_size != sizeof(Relocation) ||
        rel.bytes % sizeof(Relocation)) return Result::InvalidArgument;
    if (!rel.bytes) return Result::Ok;
    if (!virtual_contains(plan, rel.address, rel.bytes, FlagRead, true)) return Result::InvalidArgument;
    const auto* table = file_address(bytes, plan, rel.address, rel.bytes);
    if (!table) return Result::InvalidArgument;
    const auto* records = reinterpret_cast<const Relocation*>(table);
    const uint32_t n = rel.bytes / sizeof(Relocation);
    // Restrict relocation work and reject duplicate writes to the same word.
    if (n > 4096u) return Result::CapacityExceeded;
    for (uint32_t i = 0; i < n; ++i) {
        const auto& r = records[i];
        if (relocation_type(r.info) != RelocationRelative || relocation_symbol(r.info) != 0)
            return Result::Unsupported;
        if ((r.offset & 7u) || !virtual_contains(plan, r.offset, 8, FlagWrite))
            return Result::InvalidArgument;
        // The restricted module profile supports internal relative pointers only.
        // Reject negative or out-of-image explicit RELA addends before allocation.
        if (r.addend < 0 || !virtual_contains(plan, static_cast<uint64_t>(r.addend), 1, 0))
            return Result::InvalidArgument;
        if (overlaps(r.offset, 8, rel.address, rel.bytes) ||
            overlaps(r.offset, 8, plan.dynamic.vaddr, plan.dynamic.memsz))
            return Result::InvalidArgument;
        for (uint32_t j = 0; j < i; ++j) {
            if (records[j].offset == r.offset) return Result::InvalidArgument;
        }
    }
    return Result::Ok;
}

void zero_memory(uint8_t* destination, uint32_t bytes) {
    volatile uint8_t* out = destination;
    for (uint32_t i = 0; i < bytes; ++i) out[i] = 0;
}

void copy_memory(uint8_t* destination, const uint8_t* source, uint32_t bytes) {
    for (uint32_t i = 0; i < bytes; ++i) destination[i] = source[i];
}

void write_word(uint8_t* p, uint64_t value) {
    for (uint32_t i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(value >> (i * 8));
}

} // namespace

Result ElfLoader::validate(const void* data, uint32_t size) {
    LoadPlan plan = {};
    Result result = make_plan(data, size, plan);
    if (result != Result::Ok) return result;
    RelocationPlan rel = {};
    return plan_relocations(static_cast<const uint8_t*>(data), plan, rel);
}

Result ElfLoader::load(const void* data, uint32_t size, LoadedImage* out) {
    if (!out || out->allocation) return Result::InvalidArgument;
    if (!PhysicalMemory::ready()) return Result::Unsupported;
    const auto* bytes = static_cast<const uint8_t*>(data);
    LoadPlan plan = {};
    Result result = make_plan(data, size, plan);
    if (result != Result::Ok) return result;
    RelocationPlan rel = {};
    result = plan_relocations(bytes, plan, rel);
    if (result != Result::Ok) return result;

    const uint32_t pages = plan.size / PageSize;
    const uintptr_t allocation = PhysicalMemory::allocate(pages);
    if (!allocation) return Result::CapacityExceeded;
    if (allocation < plan.base || plan.size > static_cast<uintptr_t>(-1) - allocation) {
        PhysicalMemory::release(allocation, pages);
        return Result::Failed;
    }
    auto* memory = reinterpret_cast<uint8_t*>(allocation);
    const uintptr_t bias = allocation - plan.base;
    zero_memory(memory, plan.size);
    for (uint32_t i = 0; i < plan.count; ++i) {
        const auto& p = plan.segments[i];
        copy_memory(memory + (p.vaddr - plan.base), bytes + p.offset, p.filesz);
    }

    if (rel.bytes) {
        const auto* records = reinterpret_cast<const Relocation*>(file_address(bytes, plan, rel.address, rel.bytes));
        const uint32_t count = rel.bytes / sizeof(Relocation);
        for (uint32_t i = 0; i < count; ++i) {
            auto* target = memory + (records[i].offset - plan.base);
            // R_X86_64_RELATIVE: B + A, using the explicit signed RELA addend.
            const int64_t signed_addend = records[i].addend;
            if (signed_addend < 0 ||
                !virtual_contains(plan, static_cast<uint64_t>(signed_addend), 1, 0) ||
                static_cast<uint64_t>(signed_addend) > UINT64_MAX - bias) {
                zero_memory(memory, plan.size);
                PhysicalMemory::release(allocation, pages);
                return Result::InvalidArgument;
            }
            write_word(target, bias + static_cast<uint64_t>(signed_addend));
        }
    }

    LoadedImage image = {};
    image.allocation = allocation;
    image.page_count = pages;
    image.virtual_base = plan.base;
    image.image_size = plan.size;
    image.entry = bias + plan.entry;
    image.segment_count = plan.count;
    for (uint32_t i = 0; i < plan.count; ++i) {
        // make_plan has bounded both values to MaxImageBytes before narrowing.
        image.segments[i] = {static_cast<uint32_t>(plan.segments[i].vaddr),
                             static_cast<uint32_t>(plan.segments[i].memsz),
                             plan.segments[i].flags};
    }
    if (!contains(image, image.entry, 1, FlagExecute)) {
        zero_memory(memory, plan.size);
        PhysicalMemory::release(allocation, pages);
        return Result::InvalidArgument;
    }
    *out = image;
    return Result::Ok;
}

bool ElfLoader::contains(const LoadedImage& image, uintptr_t address,
                         uint32_t size, uint32_t required_flags) {
    if (!image.allocation || !size || !image.image_size ||
        image.segment_count > MaxLoadSegments || address < image.allocation) return false;
    const uintptr_t offset = address - image.allocation;
    if (offset >= image.image_size || size > image.image_size - offset) return false;
    const uint64_t virtual_address = static_cast<uint64_t>(image.virtual_base) + offset;
    for (uint32_t i = 0; i < image.segment_count; ++i) {
        const auto& p = image.segments[i];
        if ((p.flags & required_flags) != required_flags || virtual_address < p.virtual_address) continue;
        const uint64_t delta = virtual_address - p.virtual_address;
        if (delta <= p.memory_size && size <= p.memory_size - delta) return true;
    }
    return false;
}

bool ElfLoader::unload(LoadedImage* image) {
    if (!image || !image->allocation || !image->page_count ||
        image->page_count > MaxImageBytes / PageSize ||
        image->image_size != image->page_count * PageSize) return false;
    // Only the owner may call unload, after all callback references are removed.
    if (!PhysicalMemory::release(image->allocation, image->page_count)) return false;
    *image = {};
    return true;
}

} // namespace Loader
} // namespace YuanxiangOS
