#include "sdhci_command.h"
#include "sdio.h"

namespace YuanxiangOS::Net::SDHCI {
namespace {
constexpr uint16_t Argument = 0x08;
constexpr uint16_t Command = 0x0e;
constexpr uint16_t Response = 0x10;
constexpr uint16_t PresentState = 0x24;
constexpr uint16_t InterruptStatus = 0x30;
constexpr uint16_t ErrorStatus = 0x32;
constexpr uint16_t CommandComplete = 1u;
constexpr uint16_t ErrorInterrupt = 0x8000u;
constexpr uint32_t PollLimit = 1000000u;

bool expired(const CommandIO& io, uint32_t start, uint32_t timeout) {
    return uint32_t(io.ticks(io.context) - start) >= timeout;
}
}

CommandResult CommandEngine::execute(uint8_t command, uint32_t argument,
                                    uint32_t& response, uint32_t timeout_ticks) {
    response = 0;
    if (failed_) return CommandResult::RecoveryRequired;
    if (!io_.read16 || !io_.read32 || !io_.write16 || !io_.write32 ||
        !io_.ticks || !timeout_ticks || timeout_ticks > 1000u) return CommandResult::Invalid;
    // Restrict this engine to SDIO discovery and direct I/O commands.
    // CMD53 data transfer requires a separate bounded PIO engine.
    uint16_t flags = 0;
    switch (command) {
        case 0: flags = 0; break;
        case 5: flags = 2; break; // R4: no CRC/index check.
        case 3:
        case 7:
        case 52: flags = 0x1au; break; // 48-bit response with CRC and index.
        default: return CommandResult::Invalid;
    }
    if (command == 7) flags = 0x1bu; // R1b includes busy response.
    auto* context = io_.context;
    const uint32_t start = io_.ticks(context);
    bool available = false;
    for (uint32_t i = 0; i != PollLimit; ++i) {
        if (!(io_.read32(context, PresentState) & 3u)) { available = true; break; }
        if (expired(io_, start, timeout_ticks)) break;
    }
    if (!available) return CommandResult::Busy;
    // Clear only command completion and error status, preserving unrelated IRQs.
    io_.write16(context, ErrorStatus, 0xffffu);
    io_.write16(context, InterruptStatus, CommandComplete | ErrorInterrupt);
    io_.write32(context, Argument, argument);
    io_.write16(context, Command, static_cast<uint16_t>((uint16_t(command) << 8) | flags));
    for (uint32_t i = 0; i != PollLimit; ++i) {
        const uint16_t status = io_.read16(context, InterruptStatus);
        if ((status & ErrorInterrupt) || io_.read16(context, ErrorStatus)) {
            failed_ = true;
            return CommandResult::ControllerError;
        }
        if (status & CommandComplete) {
            const uint32_t value = command ? io_.read32(context, Response) : 0;
            io_.write16(context, InterruptStatus, CommandComplete);
            if (command == 7) {
                for (uint32_t j = 0; j != PollLimit; ++j) {
                    if (!(io_.read32(context, PresentState) & 2u)) {
                        response = value;
                        return CommandResult::Ok;
                    }
                    if (expired(io_, start, timeout_ticks)) break;
                }
                failed_ = true;
                return CommandResult::Timeout;
            }
            response = value;
            return CommandResult::Ok;
        }
        if (expired(io_, start, timeout_ticks)) break;
    }
    failed_ = true;
    return CommandResult::Timeout;
}

}

namespace YuanxiangOS::Net::SDHCI {

CommandResult CommandEngine::transfer(uint32_t argument, uint8_t* buffer, uint16_t bytes, uint32_t timeout_ticks) {
    if (failed_) return CommandResult::RecoveryRequired;
    if (!buffer || !bytes || bytes > 512 || !timeout_ticks || timeout_ticks > 1000 ||
        !io_.read16 || !io_.read32 || !io_.write16 || !io_.write32 || !io_.ticks) return CommandResult::Invalid;
    // Only one finite byte-mode block is supported. Reject block mode.
    if (argument & (1u << 27)) return CommandResult::Invalid;
    const uint32_t count = argument & 0x1ffu;
    if ((count ? count : 512u) != bytes) return CommandResult::Invalid;
    const uint32_t address = (argument >> 9) & 0x1ffffu;
    if ((argument & (1u << 26)) && uint32_t(bytes - 1u) > 0x1ffffu - address) return CommandResult::Invalid;
    const bool write = (argument & (1u << 31)) != 0;
    auto* context = io_.context;
    const uint32_t start = io_.ticks(context);
    constexpr uint16_t TransferComplete = 2u;
    constexpr uint16_t WriteReady = 1u << 4;
    constexpr uint16_t ReadReady = 1u << 5;
    const uint16_t ready = write ? WriteReady : ReadReady;
    bool available = false;
    for (uint32_t i = 0; i != PollLimit; ++i) {
        if (!(io_.read32(context, PresentState) & 3u)) { available = true; break; }
        if (expired(io_, start, timeout_ticks)) break;
    }
    if (!available) return CommandResult::Busy;
    io_.write16(context, ErrorStatus, 0xffffu);
    io_.write16(context, InterruptStatus, CommandComplete | TransferComplete | WriteReady | ReadReady | ErrorInterrupt);
    // Single block, PIO, no DMA, no Auto CMD12/23.
    io_.write16(context, 0x04, bytes);
    io_.write16(context, 0x06, 1);
    io_.write32(context, Argument, argument);
    io_.write16(context, 0x0c, write ? 0u : 0x10u);
    io_.write16(context, Command, 0x353au);

    auto wait_status = [&](uint16_t mask) -> CommandResult {
        for (uint32_t i = 0; i != PollLimit; ++i) {
            const uint16_t status = io_.read16(context, InterruptStatus);
            if ((status & ErrorInterrupt) || io_.read16(context, ErrorStatus)) return CommandResult::ControllerError;
            if (status & mask) return CommandResult::Ok;
            if (expired(io_, start, timeout_ticks)) break;
        }
        return CommandResult::Timeout;
    };
    auto failure = [&](CommandResult result) -> CommandResult {
        failed_ = true;
        if (!write) for (uint16_t i = 0; i != bytes; ++i) buffer[i] = 0;
        return result;
    };
    auto result = wait_status(CommandComplete);
    if (result != CommandResult::Ok) return failure(result);
    if (!SDIO::r5_success(io_.read32(context, Response))) return failure(CommandResult::ControllerError);
    io_.write16(context, InterruptStatus, CommandComplete);
    result = wait_status(ready);
    if (result != CommandResult::Ok) return failure(result);
    io_.write16(context, InterruptStatus, ready);
    for (uint16_t offset = 0; offset < bytes;) {
        uint32_t word = 0;
        if (!write) word = io_.read32(context, 0x20);
        for (unsigned lane = 0; lane != 4 && offset < bytes; ++lane, ++offset) {
            if (write) word |= uint32_t(buffer[offset]) << (lane * 8u);
            else buffer[offset] = static_cast<uint8_t>(word >> (lane * 8u));
        }
        if (write) io_.write32(context, 0x20, word);
    }
    result = wait_status(TransferComplete);
    if (result != CommandResult::Ok) return failure(result);
    io_.write16(context, InterruptStatus, TransferComplete);
    return CommandResult::Ok;
}

}
