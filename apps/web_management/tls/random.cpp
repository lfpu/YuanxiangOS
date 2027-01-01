#include <yuanxiangos/random.h>
#include <stdint.h>

extern "C" int yuanxiangos_tls_random(unsigned char* output, unsigned int size) {
    namespace U = YuanxiangOS::UserABI;
    if (!size) return 0;
    if (!output) return -1;
    unsigned int offset = 0;
    while (offset < size) {
        unsigned int count = size - offset;
        if (count > U::MaxRandomBytes) count = U::MaxRandomBytes;
        if (U::get_random(output + offset, count) != static_cast<int32_t>(count)) {
            volatile unsigned char* clear = output;
            for (unsigned int i = 0; i < size; ++i) clear[i] = 0;
            return -1;
        }
        offset += count;
    }
    return 0;
}
