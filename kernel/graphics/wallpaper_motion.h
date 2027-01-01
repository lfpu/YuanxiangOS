#ifndef YUANXIANGOS_WALLPAPER_MOTION_H
#define YUANXIANGOS_WALLPAPER_MOTION_H
#include <stdint.h>

namespace YuanxiangOS::Graphics::Wallpaper {

// Presentation policy only. Never changes hardware or scheduler state.
enum class Mode : uint8_t { Automatic, LowPower, Static };
struct MotionFrame {
    int32_t far_x, far_y;
    int32_t near_x, near_y;
    int32_t river_x, river_y;
};

// Smooth alternating movement, Q16 phase, without floating point.
constexpr uint32_t breath(uint64_t elapsed_ms, uint32_t duration_ms) {
    const uint64_t phase=elapsed_ms%(uint64_t(duration_ms)*2u);
    const uint64_t distance=phase<=duration_ms?phase:2ULL*duration_ms-phase;
    const uint64_t t=distance*65536u/duration_ms;
    return uint32_t((t*t*(196608u-2u*t))>>32);
}

constexpr MotionFrame motion_frame(uint64_t elapsed_ms) {
    const int32_t far=int32_t(breath(elapsed_ms,50000));
    const int32_t near=int32_t(breath(elapsed_ms,62000));
    const int32_t river=int32_t(breath(elapsed_ms,55000));
    // Offsets relative to the original 1440x900 composition, Q8 pixels.
    return {far*18/256,-far*4/256,
            -near*18/256,-near*4/256,
            river*14/256,-river*3/256};
}

class MotionPolicy {
    uint64_t sample_elapsed_=0, sample_idle_=0, invalid_=0;
    uint64_t last_frame_=0, phase_=0;
    bool sampled_=false, overloaded_=true, running_=false;
    unsigned recovery_=0;
public:
    Mode mode=Mode::Automatic;
    void invalidate_load() { sampled_=false; overloaded_=true; recovery_=0; }
    bool overloaded() const { return overloaded_; }
    bool running() const { return running_; }
    uint64_t phase() const { return phase_; }

    // Samples actual BSP idle accounting, not estimated whole-machine load.
    void sample_load(uint64_t elapsed,uint64_t idle,uint64_t invalid) {
        if(!sampled_ || elapsed<sample_elapsed_ || idle<sample_idle_ || invalid!=invalid_) {
            sampled_=true; overloaded_=true; recovery_=0;
        }else{
            const uint64_t dt=elapsed-sample_elapsed_;
            if(dt<1000000000ULL)return;
            const uint64_t di=idle-sample_idle_;
            if(di>dt || di<dt/5u){overloaded_=true;recovery_=0;}
            else if(di>=dt/2u){
                if(recovery_<3u)++recovery_;
                if(recovery_>=3u)overloaded_=false;
            }else recovery_=0;
        }
        sample_elapsed_=elapsed; sample_idle_=idle; invalid_=invalid;
    }

    bool advance(uint64_t now,bool desktop_blocked,bool cache_available,bool render_over_budget) {
        const bool allowed=mode==Mode::Automatic && !desktop_blocked && cache_available && !overloaded_ && !render_over_budget;
        if(!allowed){running_=false;last_frame_=now;return false;}
        if(!running_ || now<last_frame_){running_=true;last_frame_=now;return false;}
        const uint64_t dt=now-last_frame_;
        if(dt<100u)return false;
        // At most 10 FPS, no catch-up burst after a stall or suspension.
        phase_+=dt>250u?250u:dt;
        last_frame_=now;
        return true;
    }
};

static_assert(breath(0,50000)==0);
static_assert(breath(50000,50000)==65536);
static_assert(breath(100000,50000)==0);
}
#endif
