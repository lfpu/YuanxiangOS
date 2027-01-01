#include <yuanxiangos/shell_worker.h>
#include <yuanxiangos/shell_worker_frame.h>
#include <cassert>
#include <cstdio>

namespace W = YuanxiangOS::ShellWorker;

static void test_incremental_frames() {
    using R = W::FrameReader::Result;
    W::FrameReader reader;
    uint8_t header[W::HeaderBytes]{};
    const W::Type types[] = {W::Type::Command, W::Type::Output, W::Type::Complete, W::Type::Input, W::Type::InputEof, W::Type::Cancel, W::Type::ErrorOutput};
    for (auto type : types) {
        for (uint32_t bytes = 0; bytes <= W::MaxPayloadBytes; ++bytes) {
            if (!W::encode(header, type, bytes)) continue;
            reader.reset();
            assert(!reader.ready() && !reader.partial());
            for (uint32_t i = 0; i < W::HeaderBytes; ++i) {
                const bool complete = i + 1 == W::HeaderBytes && !bytes;
                assert(reader.feed(header[i]) == (complete ? R::Complete : R::Pending));
                assert(reader.partial() == !complete);
            }
            for (uint32_t i = 0; i < bytes; ++i) {
                assert(reader.feed(static_cast<uint8_t>(i)) == (i + 1 == bytes ? R::Complete : R::Pending));
            }
            assert(reader.ready() && !reader.partial());
            assert(reader.header().type == type && reader.header().bytes == bytes);
            for (uint32_t i = 0; i < bytes; ++i) assert(reader.data()[i] == static_cast<uint8_t>(i));
            assert(reader.feed(0) == R::Invalid);
        }
    }
    reader.reset();
    assert(W::encode(header, W::Type::InputEof, 0));
    header[0] = W::Version - 1;
    for (unsigned i = 0; i < W::HeaderBytes - 1; ++i) assert(reader.feed(header[i]) == R::Pending);
    assert(reader.feed(header[W::HeaderBytes - 1]) == R::Invalid);
    assert(reader.feed(0) == R::Invalid);
    reader.reset();
    assert(W::encode(header, W::Type::Cancel, 0));
    for (unsigned i = 0; i < W::HeaderBytes; ++i)
        assert(reader.feed(header[i]) == (i + 1 == W::HeaderBytes ? R::Complete : R::Pending));
    std::puts("[PASS] Incremental frame fragmentation, binary payloads, zero-length controls and invalid frame rejection");
}

int main() {
    test_incremental_frames();
    uint8_t header[W::HeaderBytes]{};
    W::Header decoded{};
    uint32_t accepted = 0, rejected = 0;
    // Exhaustively inspect all type and 16-bit payload-length combinations.
    for (uint32_t type = 0; type < 256; ++type) {
        for (uint32_t bytes = 0; bytes <= 65535u; ++bytes) {
            const bool expected = (type == 1 && bytes <= 128) ||
                                  (type == 2 && bytes >= 1 && bytes <= 256) ||
                                  (type == 3 && bytes == 4) ||
                (type == 4 && bytes >= 1 && bytes <= 256) ||
                ((type == 5 || type == 6) && bytes == 0) ||
                (type == 7 && bytes >= 1 && bytes <= 256);
            header[0] = W::Version;
            header[1] = static_cast<uint8_t>(type);
            header[2] = static_cast<uint8_t>(bytes);
            header[3] = static_cast<uint8_t>(bytes >> 8);
            assert(W::decode(header, decoded) == expected);
            assert(W::encode(header, static_cast<W::Type>(type), bytes) == expected);
            if (expected) {
                assert(static_cast<uint32_t>(decoded.type) == type && decoded.bytes == bytes);
                ++accepted;
            } else {
                assert(decoded.bytes == 0 && static_cast<uint32_t>(decoded.type) == 0);
                ++rejected;
            }
        }
    }
    assert(accepted == 900);
    assert(accepted + rejected == 16777216u);
    for (uint32_t version = 0; version < 256; ++version) {
        assert(W::encode(header, W::Type::Command, 128));
        header[0] = static_cast<uint8_t>(version);
        assert(W::decode(header, decoded) == (version == W::Version));
    }
    constexpr uint32_t invalid_lengths[] = {65536u, 65537u, 0x10000000u, UINT32_MAX};
    for (auto bytes : invalid_lengths) {
        assert(!W::encode(header, W::Type::Command, bytes));
        assert(!W::encode(header, W::Type::Output, bytes));
        assert(!W::encode(header, W::Type::Complete, bytes));
        assert(!W::encode(header, W::Type::Input, bytes));
        assert(!W::encode(header, W::Type::InputEof, bytes));
        assert(!W::encode(header, W::Type::Cancel, bytes));
        assert(!W::encode(header, W::Type::ErrorOutput, bytes));
    }
    uint8_t status[4]{};
    constexpr uint32_t statuses[] = {0, 1, 127, 255, 256, 65535, 0x12345678u, UINT32_MAX};
    for (auto value : statuses) {
        W::encode_status(status, value);
        for (uint32_t i = 0; i < 4; ++i)
            assert(status[i] == static_cast<uint8_t>(value >> (8 * i)));
        assert(W::decode_status(status) == value);
    }
    std::printf("[PASS] ShellWorker protocol: %u valid and %u rejected type/length combinations\n", accepted, rejected);
    std::puts("[PASS] All protocol versions, oversized lengths and little-endian completion status");
    return 0;
}
