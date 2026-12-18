#ifndef GRAPHOS_ELF32_H
#define GRAPHOS_ELF32_H

#include <stdint.h>

namespace GraphOS {
namespace ELF32 {

constexpr uint8_t Class32 = 1;
constexpr uint8_t LittleEndian = 1;
constexpr uint32_t CurrentVersion = 1;
constexpr uint16_t DynamicObject = 3;
constexpr uint16_t Machine386 = 3;
constexpr uint32_t ProgramLoad = 1;
constexpr uint32_t ProgramDynamic = 2;
constexpr uint32_t ProgramInterpreter = 3;
constexpr uint32_t ProgramTLS = 7;
constexpr uint32_t ProgramGNUStack = 0x6474E551u;
constexpr uint32_t FlagExecute = 1;
constexpr uint32_t FlagWrite = 2;
constexpr uint32_t FlagRead = 4;
constexpr uint32_t RelocationRelative386 = 8;

enum DynamicTag : int32_t {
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

struct Header {
    uint8_t ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint32_t entry;
    uint32_t phoff;
    uint32_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
} __attribute__((packed));

struct ProgramHeader {
    uint32_t type;
    uint32_t offset;
    uint32_t vaddr;
    uint32_t paddr;
    uint32_t filesz;
    uint32_t memsz;
    uint32_t flags;
    uint32_t align;
} __attribute__((packed));

struct DynamicEntry {
    int32_t tag;
    uint32_t value;
} __attribute__((packed));

struct Relocation {
    uint32_t offset;
    uint32_t info;
} __attribute__((packed));

inline uint32_t relocation_type(uint32_t info) { return info & 0xFFu; }
inline uint32_t relocation_symbol(uint32_t info) { return info >> 8; }

static_assert(sizeof(Header) == 52, "ELF32 header layout");
static_assert(sizeof(ProgramHeader) == 32, "ELF32 program header layout");
static_assert(sizeof(DynamicEntry) == 8, "ELF32 dynamic entry layout");
static_assert(sizeof(Relocation) == 8, "ELF32 relocation layout");

} // namespace ELF32
} // namespace GraphOS

#endif
