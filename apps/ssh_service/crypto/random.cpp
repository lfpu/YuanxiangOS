#include <yuanxiangos/random.h>
#include <stdint.h>

extern "C" void genrandom(unsigned char* buffer, unsigned int length) {
    namespace U = YuanxiangOS::UserABI;
    if (!buffer && length) U::exit(120);
    unsigned int offset = 0;
    while (offset < length) {
        unsigned int count = length - offset;
        if (count > U::MaxRandomBytes) count = U::MaxRandomBytes;
        if (U::get_random(buffer + offset, count) != static_cast<int32_t>(count)) {
            volatile unsigned char* clear = buffer;
            for (unsigned int i = 0; i != length; ++i) clear[i] = 0;
            U::exit(121);
        }
        offset += count;
    }
}
