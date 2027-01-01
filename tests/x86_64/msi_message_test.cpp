#include "../../kernel/platform/msi_message.h"
#include <assert.h>

using namespace YuanxiangOS::Platform::Msi;

int main() {
    Message message{};
    assert(encode_message(0, FirstVector, message));
    assert(message.address_low == 0xfee00000u);
    assert(message.address_high == 0);
    assert(message.data == 0x50u);
    assert(encode_message(254, LastVector, message));
    assert(message.address_low == 0xfeefe000u);
    assert(message.data == 0x5fu);
    for (uint32_t vector = 0; vector < 256; ++vector) {
        const bool allowed = vector >= FirstVector && vector <= LastVector;
        assert(encode_message(1, vector, message) == allowed);
        if (allowed) {
            assert(message.address_low == 0xfee01000u);
            assert(message.address_high == 0);
            assert(message.data == vector);
        } else {
            assert(!message.address_low && !message.address_high && !message.data);
        }
    }
    assert(!encode_message(255, FirstVector, message));
    assert(!encode_message(256, FirstVector, message));
    assert(!encode_message(UINT32_MAX, FirstVector, message));
    assert(!encode_message(0, 256, message));
    assert(!encode_message(0, UINT32_MAX, message));
    return 0;
}
