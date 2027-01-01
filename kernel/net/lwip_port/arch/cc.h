#ifndef YUANXIANGOS_LWIP_ARCH_CC_H
#define YUANXIANGOS_LWIP_ARCH_CC_H
#include <stdint.h>
#include <stddef.h>

#define BYTE_ORDER LITTLE_ENDIAN
#define LWIP_NO_CTYPE_H 1
#define LWIP_NO_UNISTD_H 1

/* YuanxiangOS AMD64 uses LP64. Provide the signed size type explicitly
 * because the freestanding port does not include POSIX unistd.h.
 */
typedef __PTRDIFF_TYPE__ ssize_t;
#ifndef SSIZE_MAX
#define SSIZE_MAX __PTRDIFF_MAX__
#endif
#define LWIP_NO_INTTYPES_H 1
#define X8_F "02x"
#define U16_F "u"
#define S16_F "d"
#define X16_F "x"
#define U32_F "u"
#define S32_F "d"
#define X32_F "x"
#define SZT_F "zu"

#ifdef __cplusplus
extern "C" {
#endif
uint32_t yuanxiangos_lwip_random(void);
void yuanxiangos_lwip_assert(const char* message);
#ifdef __cplusplus
}
#endif

#define LWIP_RAND() yuanxiangos_lwip_random()
#define LWIP_PLATFORM_DIAG(args) do { } while (0)
#define LWIP_PLATFORM_ASSERT(message) yuanxiangos_lwip_assert(message)
#define LWIP_PROVIDE_ERRNO 1
#endif
