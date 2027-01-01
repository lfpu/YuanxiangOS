#ifndef YUANXIANGOS_STORAGE_READ_COMPLETION_H
#define YUANXIANGOS_STORAGE_READ_COMPLETION_H

#include "block_device.h"

namespace YuanxiangOS::Storage {

// Main-context-only request ownership. No caller pointers are retained.
// A request generation is independent of the device attachment generation.
// Cancellation after hardware publication never implies DMA quiescence.
class ReadCompletion {
public:
    enum class State : uint8_t { Empty, Reserved, Submitted, Abandoned, Completed, Quarantined };
    struct Ticket {
        DeviceId device=InvalidDevice;
        MediaGeneration media=InvalidGeneration;
        uint64_t sequence=0;
    };

    bool reserve(DeviceId device,MediaGeneration media,uint32_t sectors,Ticket& ticket) noexcept {
        if (state_!=State::Empty || !device || !media || !sectors ||
            sectors>MaxTransferSectors || sequence_==UINT64_MAX) return false;
        ++sequence_;
        ticket_={device,media,sequence_};
        bytes_=sectors*SectorBytes;
        result_=Result::Busy;
        state_=State::Reserved;
        ticket=ticket_;
        return true;
    }

    bool publish(const Ticket& ticket) noexcept {
        if (!matches(ticket) || state_!=State::Reserved) return false;
        state_=State::Submitted;
        return true;
    }

    bool cancel(const Ticket& ticket) noexcept {
        if (!matches(ticket)) return false;
        if (state_==State::Reserved || state_==State::Completed) {
            clear();
            return true;
        }
        if (state_==State::Submitted) {
            state_=State::Abandoned;
            return true;
        }
        return state_==State::Abandoned;
    }

    // The backend must independently validate descriptor completion or
    // confirmed reset. Without that evidence retain ownership permanently.
    bool finish(const Ticket& ticket,Result result,bool quiesced) noexcept {
        if (!matches(ticket) || (state_!=State::Submitted && state_!=State::Abandoned) ||
            result==Result::Busy) return false;
        if (!quiesced) {
            result_=Result::DeviceFailed;
            state_=State::Quarantined;
            return true;
        }
        if (state_==State::Abandoned) {
            clear();
            return true;
        }
        result_=result;
        state_=State::Completed;
        return true;
    }

    bool inspect(const Ticket& ticket,State& state,Result& result,uint32_t& bytes) const noexcept {
        if (!matches(ticket)) return false;
        state=state_;
        result=result_;
        bytes=bytes_;
        return true;
    }

    // Successful data collection must additionally prove that the current
    // attachment still matches ticket.media. The caller owns that check.
    bool retire(const Ticket& ticket) noexcept {
        if (!matches(ticket) || state_!=State::Completed) return false;
        clear();
        return true;
    }

    State state() const noexcept { return state_; }

private:
    bool matches(const Ticket& ticket) const noexcept {
        return state_!=State::Empty && ticket.sequence && ticket.sequence==ticket_.sequence &&
            ticket.device==ticket_.device && ticket.media==ticket_.media;
    }
    void clear() noexcept {
        ticket_={};
        bytes_=0;
        result_=Result::Busy;
        state_=State::Empty;
    }
    uint64_t sequence_=0;
    Ticket ticket_{};
    uint32_t bytes_=0;
    Result result_=Result::Busy;
    State state_=State::Empty;
};

}
#endif
