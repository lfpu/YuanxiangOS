#ifndef YUANXIANGOS_WEB_PEER_OWNERSHIP_PROBE_H
#define YUANXIANGOS_WEB_PEER_OWNERSHIP_PROBE_H
#if !defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#error Web peer ownership probe is restricted to isolated acceptance
#endif
#include <stdint.h>

namespace YuanxiangOS::Runtime::WebPeerOwnershipProbe {
// Actual CPL3 SocketPeer syscall against a supervisor-supplied live handle.
// The probe has valid private writable output memory and no socket authority.
inline constexpr uint8_t Program[] = {
    0x48,0x83,0xec,0x10,                 // sub rsp,16
    0xb8,0x43,0x00,0x00,0x00,            // mov eax,67
    0xbb,0x00,0x00,0x00,0x00,            // mov ebx,foreign_handle
    0x48,0x89,0xe1,                      // mov rcx,rsp
    0xba,0x08,0x00,0x00,0x00,            // mov edx,8
    0x31,0xf6,0x31,0xff,0xcd,0x80,       // zero reserved args; int 80h
    0x83,0xf8,0xf3,                      // cmp eax,-13
    0x0f,0x95,0xc3,                      // setne bl
    0x0f,0xb6,0xdb,                      // movzx ebx,bl
    0xb8,0x01,0x00,0x00,0x00,            // mov eax,Exit
    0xcd,0x80,0x0f,0x0b
};
inline constexpr unsigned ForeignHandleOffset = 10;
static_assert(Program[ForeignHandleOffset-1] == 0xbb);
static_assert(ForeignHandleOffset+4 <= sizeof(Program));

inline bool prepare(uint32_t handle, uint8_t (&output)[sizeof(Program)]) {
    if (!handle || handle > 0x7fffffffu) return false;
    for (unsigned i=0; i<sizeof(Program); ++i) output[i]=Program[i];
    for (unsigned i=0; i<4; ++i)
        output[ForeignHandleOffset+i]=static_cast<uint8_t>(handle>>(8*i));
    return true;
}
}
#endif
