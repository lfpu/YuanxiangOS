#ifndef YUANXIANGOS_ELF64_H
#define YUANXIANGOS_ELF64_H

#include <stdint.h>

namespace YuanxiangOS {
namespace ELF64 {

constexpr uint8_t Class64 = 2;
constexpr uint8_t LittleEndian = 1;
constexpr uint32_t CurrentVersion = 1;
constexpr uint16_t Executable = 2;
constexpr uint16_t DynamicObject = 3;
constexpr uint16_t MachineX86_64 = 62;
constexpr uint32_t ProgramLoad = 1;
constexpr uint32_t ProgramDynamic = 2;
constexpr uint32_t ProgramInterpreter = 3;
constexpr uint32_t ProgramTLS = 7;
constexpr uint32_t ProgramGNUStack = 0x6474E551u;
constexpr uint32_t FlagExecute = 1;
constexpr uint32_t FlagWrite = 2;
constexpr uint32_t FlagRead = 4;
constexpr uint32_t RelocationRelative = 8;

enum DynamicTag : int64_t {
    DT_Null = 0, DT_Needed = 1, DT_PLTRelSize = 2,
    DT_PLTGOT = 3, DT_Hash = 4, DT_StringTable = 5,
    DT_SymbolTable = 6, DT_Rela = 7, DT_RelaSize = 8,
    DT_RelaEntry = 9, DT_StringSize = 10, DT_SymbolEntry = 11,
    DT_Init = 12, DT_Fini = 13, DT_Soname = 14,
    DT_RPath = 15, DT_Symbolic = 16, DT_Rel = 17,
    DT_RelSize = 18, DT_RelEntry = 19, DT_PLTRel = 20,
    DT_Debug = 21, DT_TextRel = 22, DT_JmpRel = 23,
    DT_BindNow = 24, DT_InitArray = 25, DT_FiniArray = 26,
    DT_InitArraySize = 27, DT_FiniArraySize = 28,
    DT_Flags = 30, DT_PreinitArray = 32, DT_PreinitArraySize = 33,
    DT_RelrSize = 35, DT_Relr = 36, DT_RelrEntry = 37
};

struct __attribute__((packed)) Header {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
};

struct __attribute__((packed)) ProgramHeader {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t align;
};

struct __attribute__((packed)) SectionHeader {
    uint32_t name;
    uint32_t type;
    uint64_t flags;
    uint64_t address;
    uint64_t offset;
    uint64_t size;
    uint32_t link;
    uint32_t info;
    uint64_t alignment;
    uint64_t entry_size;
};

struct __attribute__((packed)) DynamicEntry {
    int64_t tag;
    uint64_t value;
};

// AMD64 uses explicit signed addends in RELA relocations.
struct __attribute__((packed)) Relocation {
    uint64_t offset;
    uint64_t info;
    int64_t addend;
};

inline uint32_t relocation_type(uint64_t info) {
    return static_cast<uint32_t>(info);
}
inline uint32_t relocation_symbol(uint64_t info) {
    return static_cast<uint32_t>(info >> 32);
}

static_assert(sizeof(Header) == 64, "ELF64 header layout");
static_assert(sizeof(ProgramHeader) == 56, "ELF64 program header layout");
static_assert(sizeof(SectionHeader) == 64, "ELF64 section header layout");
static_assert(sizeof(DynamicEntry) == 16, "ELF64 dynamic entry layout");
static_assert(sizeof(Relocation) == 24, "ELF64 RELA layout");
static_assert(__builtin_offsetof(ProgramHeader, flags) == 4, "ELF64 flags offset");
static_assert(__builtin_offsetof(ProgramHeader, offset) == 8, "ELF64 file offset layout");

}
}

#endif
