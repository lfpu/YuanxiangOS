#include "user_elf_loader.h"
#include "elf64.h"
#include "../process/process.h"
#include "../memory/physical_memory.h"

namespace YuanxiangOS {
namespace Loader {
namespace {

using Memory::PageSize;
using ELF64::Header;
using ELF64::ProgramHeader;
constexpr uintptr_t ImageBegin = Process::UserImageBase;
constexpr uintptr_t ImageEnd = Process::UserStackTop - (Process::UserStackPages + 1u) * PageSize;
constexpr uint32_t MaxFileBytes = 4u * 1024u * 1024u;

bool file_range(uint64_t offset, uint64_t count, uint32_t bytes) {
    return offset <= bytes && count <= bytes - offset;
}

void clear_plan(UserLoadPlan& plan) {
    auto* p = reinterpret_cast<volatile uint8_t*>(&plan);
    for (uint32_t i = 0; i < sizeof(plan); ++i) p[i] = 0;
}

}

bool UserElfLoader::validate(const void* image, uint32_t bytes, UserLoadPlan& plan) {
    clear_plan(plan);
    if (!image || bytes < sizeof(Header) || bytes > MaxFileBytes) return false;
    const auto* data = static_cast<const uint8_t*>(image);
    const auto* h = reinterpret_cast<const Header*>(data);
    if (h->ident[0] != 0x7F || h->ident[1] != 'E' || h->ident[2] != 'L' || h->ident[3] != 'F' ||
        h->ident[4] != ELF64::Class64 || h->ident[5] != ELF64::LittleEndian ||
        h->ident[6] != ELF64::CurrentVersion || h->type != 2u || h->machine != ELF64::MachineX86_64 ||
        h->version != ELF64::CurrentVersion || h->flags != 0 || h->ehsize != sizeof(Header) ||
        h->phentsize != sizeof(ProgramHeader) || !h->phnum || h->phnum > 32u ||
        h->phoff < sizeof(Header)) return false;
    if (!file_range(h->phoff, h->phnum * sizeof(ProgramHeader), bytes)) return false;
    UserLoadPlan candidate = {};
    bool entry_valid = false;
    for (uint32_t i = 0; i < h->phnum; ++i) {
        const auto* ph = reinterpret_cast<const ProgramHeader*>(data + h->phoff + i * sizeof(ProgramHeader));
        if (ph->type == 0) continue;
        if (ph->type == ELF64::ProgramGNUStack) {
            if (ph->flags & ELF64::FlagExecute) return false;
            continue;
        }
        // Strict static executable profile; unsupported segment types are rejected.
        if (ph->type != ELF64::ProgramLoad) return false;
        if (!ph->memsz || ph->filesz > ph->memsz || !file_range(ph->offset, ph->filesz, bytes)) return false;
        if (ph->vaddr < ImageBegin || ph->vaddr >= ImageEnd || ph->memsz > ImageEnd - ph->vaddr) return false;
        if ((ph->flags & ~7u) || !(ph->flags & ELF64::FlagRead) ||
            ((ph->flags & ELF64::FlagWrite) && (ph->flags & ELF64::FlagExecute))) return false;
        if (ph->align > 1u && ((ph->align & (ph->align - 1u)) ||
            (ph->vaddr & (ph->align - 1u)) != (ph->offset & (ph->align - 1u)))) return false;
        if ((ph->vaddr & 4095u) != (ph->offset & 4095u)) return false;
        const uintptr_t start = ph->vaddr & ~static_cast<uint64_t>(PageSize - 1u);
        const uintptr_t end = (ph->vaddr + ph->memsz + PageSize - 1u) & ~static_cast<uint64_t>(PageSize - 1u);
        const uint64_t pages = (end - start) / PageSize;
        if (!pages || pages > MaxUserImagePages - candidate.total_pages || candidate.segment_count >= MaxUserSegments) return false;
        for (uint32_t j = 0; j < candidate.segment_count; ++j) {
            const auto& prior = candidate.segments[j];
            const uintptr_t prior_end = prior.first_page + static_cast<uintptr_t>(prior.page_count) * PageSize;
            if (start < prior_end && end > prior.first_page) return false;
        }
        auto& segment = candidate.segments[candidate.segment_count++];
        segment.address = ph->vaddr;
        // File bounds and maximum image pages were checked before narrowing.
        segment.file_offset = static_cast<uint32_t>(ph->offset);
        segment.file_bytes = static_cast<uint32_t>(ph->filesz);
        segment.memory_bytes = static_cast<uint32_t>(ph->memsz);
        segment.first_page = start;
        segment.page_count = static_cast<uint32_t>(pages);
        segment.flags = ph->flags;
        candidate.total_pages += static_cast<uint32_t>(pages);
        if ((ph->flags & ELF64::FlagExecute) && h->entry >= ph->vaddr &&
            h->entry - ph->vaddr < ph->filesz) entry_valid = true;
    }
    if (!candidate.segment_count || !entry_valid) return false;
    candidate.entry = h->entry;
    plan = candidate;
    return true;
}

bool UserElfLoader::self_test() {
    // Small synthetic ELF fixture. No executable code is invoked here.
    alignas(8) uint8_t image[512] = {};
    auto* h = reinterpret_cast<Header*>(image);
    h->ident[0] = 0x7F;
    h->ident[1] = 'E'; h->ident[2] = 'L'; h->ident[3] = 'F';
    h->ident[4] = ELF64::Class64; h->ident[5] = 1; h->ident[6] = 1;
    h->type = ELF64::Executable; h->machine = ELF64::MachineX86_64; h->version = 1;
    h->entry = ImageBegin + 256;
    h->ehsize = sizeof(Header);
    h->phoff = sizeof(Header);
    h->phentsize = sizeof(ProgramHeader);
    h->phnum = 1;
    auto* ph = reinterpret_cast<ProgramHeader*>(image + h->phoff);
    ph->type = ELF64::ProgramLoad;
    ph->offset = 256;
    ph->vaddr = ImageBegin + 256;
    ph->filesz = 16;
    ph->memsz = 128;
    ph->flags = ELF64::FlagRead | ELF64::FlagExecute;
    ph->align = PageSize;
    UserLoadPlan plan = {};
    if (!validate(image, sizeof(image), plan) || plan.entry != h->entry ||
        plan.segment_count != 1 || plan.total_pages != 1 || plan.segments[0].file_bytes != 16 ||
        plan.segments[0].memory_bytes != 128) return false;
    h->type = 3;
    if (validate(image, sizeof(image), plan)) return false;
    h->type = 2;
    ph->filesz = 129;
    if (validate(image, sizeof(image), plan)) return false;
    ph->filesz = 16;
    ph->flags = 7;
    if (validate(image, sizeof(image), plan)) return false;
    ph->flags = 5;
    ph->memsz = 0xFFFFFFFFu;
    if (validate(image, sizeof(image), plan)) return false;
    ph->memsz = 128;
    h->entry = 0x100000u;
    if (validate(image, sizeof(image), plan)) return false;
    h->entry = ImageBegin + 256;
    h->phoff = 0x100000040ULL;
    if (validate(image, sizeof(image), plan)) return false;
    h->phoff = sizeof(Header);
    ph->type = ELF64::ProgramInterpreter;
    if (validate(image, sizeof(image), plan)) return false;
    ph->type = ELF64::ProgramLoad;
    h->phnum = 2;
    auto* second = ph + 1;
    *second = *ph;
    if (validate(image, sizeof(image), plan)) return false;
    h->phnum = 1;
    if (validate(image, 63, plan)) return false;
    if (validate(image, 271, plan)) return false;

    // Reject legacy ELF32 and incompatible machine identifiers.
    h->ident[4] = 1u; // ELFCLASS32: deliberately rejected.
    if (validate(image, sizeof(image), plan)) return false;
    h->ident[4] = ELF64::Class64;
    h->machine = 3u; // EM_386: deliberately rejected.
    if (validate(image, sizeof(image), plan)) return false;
    h->machine = ELF64::MachineX86_64;

    // Reject values that would become valid after accidental 32-bit truncation.
    ph->offset = 0x100000100ULL;
    if (validate(image, sizeof(image), plan)) return false;
    ph->offset = 256;
    ph->filesz = 0x100000010ULL;
    if (validate(image, sizeof(image), plan)) return false;
    ph->filesz = 16;
    ph->memsz = UINT64_MAX;
    if (validate(image, sizeof(image), plan)) return false;
    ph->memsz = 128;
    h->entry = 0x0000800000000000ULL;
    if (validate(image, sizeof(image), plan)) return false;
    h->entry = ImageBegin + 256;
    return validate(image, sizeof(image), plan);
}

}
}
