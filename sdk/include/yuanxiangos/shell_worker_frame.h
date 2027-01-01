#ifndef YUANXIANGOS_SHELL_WORKER_FRAME_H
#define YUANXIANGOS_SHELL_WORKER_FRAME_H
#include "shell_worker.h"

namespace YuanxiangOS::ShellWorker {
// Incremental decoder: retained state survives partial nonblocking reads.
// A complete frame must be consumed before another frame is accepted.
class FrameReader {
public:
    enum class Result { Pending, Complete, Invalid };
    Result feed(uint8_t byte) {
        if (invalid_ || ready_) return Result::Invalid;
        if (header_used_ < HeaderBytes) {
            header_[header_used_++] = byte;
            if (header_used_ != HeaderBytes) return Result::Pending;
            if (!decode(header_, frame_)) {
                invalid_ = true;
                return Result::Invalid;
            }
            if (!frame_.bytes) {
                ready_ = true;
                return Result::Complete;
            }
            return Result::Pending;
        }
        if (payload_used_ >= frame_.bytes || payload_used_ >= MaxPayloadBytes) {
            invalid_ = true;
            return Result::Invalid;
        }
        payload_[payload_used_++] = byte;
        if (payload_used_ == frame_.bytes) {
            ready_ = true;
            return Result::Complete;
        }
        return Result::Pending;
    }
    bool ready() const { return ready_; }
    bool partial() const { return header_used_ != 0 && !ready_; }
    const Header& header() const { return frame_; }
    const uint8_t* data() const { return payload_; }
    void reset() {
        for (auto& byte : header_) byte = 0;
        for (auto& byte : payload_) byte = 0;
        frame_ = {};
        header_used_ = payload_used_ = 0;
        ready_ = invalid_ = false;
    }
private:
    uint8_t header_[HeaderBytes]{};
    uint8_t payload_[MaxPayloadBytes]{};
    Header frame_{};
    uint32_t header_used_ = 0;
    uint32_t payload_used_ = 0;
    bool ready_ = false;
    bool invalid_ = false;
};
}
#endif
