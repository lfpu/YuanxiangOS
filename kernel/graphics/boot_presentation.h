#ifndef YUANXIANGOS_BOOT_PRESENTATION_H
#define YUANXIANGOS_BOOT_PRESENTATION_H

#include "../vga.h"
#include "jade_bi_assets.h"
#include "jade_awakening_motion.h"
#include "boot_presentation_clock.h"
#include "boot_presentation_checkpoint.h"
#include "../../sdk/include/yuanxiangos/system_brand.h"

namespace YuanxiangOS::BootPresentation {

// Single-BSP, cooperative boot presentation. All rendering happens in
// ordinary boot execution context. No worker, ISR, polling wait or allocation.
class Presenter {
    PresentationClock clock_{};
    bool active_ = false;
    bool failed_ = false;
    bool static_mode_ = false;
    bool motion_allowed_ = false;
    bool painted_ = false;
    uint64_t previous_ms_ = 0;
    const char* status_ = nullptr;
    const char* painted_status_ = nullptr;
    uint32_t previous_background_ = 0;
    Motion::Frame previous_frame_ = Motion::static_frame();
    uint32_t frame_count_ = 0;
    uint32_t checkpoint_count_ = 0;
    uint64_t frame_times_[128]{};
    Motion::Frame frame_history_[128]{};
    const char* largest_gap_status_ = nullptr;
    uint64_t largest_gap_ms_ = 0;
    uint64_t largest_gap_start_ms_ = 0;
    uint64_t last_checkpoint_ms_ = 0;
    const char* last_checkpoint_status_ = nullptr;

    // Read-only presentation counters for acceptance diagnostics.
    static void serial_text(const char* text) {
        for (unsigned i = 0; text[i] && i < 128; ++i) {
            unsigned spin = 0;
            while (!(inb(0x3fd) & 0x20u) && spin < 1000u) ++spin;
            if (spin == 1000u) return;
            outb(0x3f8, static_cast<uint8_t>(text[i]));
        }
    }

    static void serial_value(uint64_t value) {
        char digits[17]{};
        constexpr char hex[] = "0123456789abcdef";
        for (unsigned i = 0; i < 16; ++i) digits[i] = hex[(value >> (60u - i * 4u)) & 15u];
        serial_text(digits);
    }

    void report_handoff() {
        serial_text("[BOOT-VISUAL] frames=");
        serial_value(frame_count_);
        serial_text(" elapsed_ms=");
        serial_value(previous_ms_);
        serial_text(" early_tsc=");
        serial_value(clock_.early_counter_available() ? 1 : 0);
        serial_text(" last_jade_alpha=");
        serial_value(previous_frame_.jade_alpha);
        serial_text(" last_slogan_alpha=");
        serial_value(previous_frame_.slogan_alpha);
        serial_text(" checkpoints=");
        serial_value(checkpoint_count_);
        serial_text("\r\n");
        serial_text("[BOOT-VISUAL-GAP] start_ms=");
        serial_value(largest_gap_start_ms_);
        serial_text(" duration_ms=");
        serial_value(largest_gap_ms_);
        serial_text(" previous_status=");
        serial_text(largest_gap_status_ ? largest_gap_status_ : "Initial presentation");
        serial_text("\r\n");
        for (uint32_t i = 0; i < frame_count_ && i < 128; ++i) {
            serial_text("[BOOT-VISUAL-FRAME] ms=");
            serial_value(frame_times_[i]);
            serial_text(" bg=");
            serial_value(frame_history_[i].background_alpha);
            serial_text(" jade=");
            serial_value(frame_history_[i].jade_alpha);
            serial_text(" offset_y=");
            serial_value(static_cast<uint16_t>(frame_history_[i].offset_y));
            serial_text(" slogan=");
            serial_value(frame_history_[i].slogan_alpha);
            serial_text(" angle=");
            serial_value(frame_history_[i].angle);
            serial_text("\r\n");
        }
    }

    static int minimum(int a, int b) { return a < b ? a : b; }
    static int maximum(int a, int b) { return a > b ? a : b; }

    static void centered_text(const char* text, int y, uint32_t color) {
        if (!text) return;
        int x = (VGA::width() - VGA::ui_text_width(text)) / 2;
        for (unsigned i = 0; i < 350 && text[i]; ++i) {
            VGA::draw_ui_char_rgb(x, y, text[i], color, false, 16, VGA::ui_font_height());
            x += VGA::ui_char_width(text[i]);
        }
    }

    static void jade(int x, int y, int size, const Motion::Frame& frame) {
        if (!frame.jade_alpha || size < 8) return;
        using namespace BrandAssets;
        const int32_t c = Motion::cosine(frame.angle);
        const int32_t s = Motion::sine(frame.angle);
        const int32_t center = (JadeBiSize - 1) * 8192;
        for (int py = 0; py < size; ++py) {
            const int32_t dy = ((2 * py + 1 - size) * JadeBiSize * 8192) / size;
            for (int px = 0; px < size; ++px) {
                const int32_t dx = ((2 * px + 1 - size) * JadeBiSize * 8192) / size;
                const int32_t source_x = center + static_cast<int32_t>((int64_t(c) * dx + int64_t(s) * dy) / 16384) + 8192;
                const int32_t source_y = center + static_cast<int32_t>((-int64_t(s) * dx + int64_t(c) * dy) / 16384) + 8192;
                if (source_x < 0 || source_y < 0 || source_x >= JadeBiSize * 16384 || source_y >= JadeBiSize * 16384) continue;
                const int32_t sx = source_x / 16384;
                const int32_t sy = source_y / 16384;
                const uint32_t pixel = JadeBiJade[sy * JadeBiSize + sx];
                const uint8_t alpha = static_cast<uint8_t>(((pixel >> 24) * frame.jade_alpha + 127u) / 255u);
                if (alpha) VGA::blend_pixel(x + px, y + py, pixel & 0xffffffu, alpha);
            }
        }
    }

    void draw(const Motion::Frame& frame) {
        const int width = VGA::width();
        const int height = VGA::height();
        const int size = minimum(256, minimum(width / 3, height / 3));
        const int x = (width - size) / 2;
        const int y = (height - size) / 2;
        const int font_height = VGA::ui_font_height();
        const int rise = minimum(Motion::RiseDistance, maximum(0, height - y - size - font_height - 12));
        const int offset = frame.offset_y * rise / Motion::RiseDistance;
        const int status_y = maximum(0, height - 2 * font_height - 20);
        const uint32_t background = Motion::mix(0, Motion::InkBackground, frame.background_alpha);
        const bool full = !painted_ || background != previous_background_;
        const int region_top = maximum(0, y - 2);
        const int region_bottom = minimum(height, y + size + maximum(rise, font_height + 12) + 2);
        VGA::reset_clip();
        if (full) VGA::fill_rgb(0, 0, width, height, background);
        else {
            VGA::fill_rgb(0, region_top, width, region_bottom - region_top, background);
            VGA::fill_rgb(0, status_y, width, height - status_y, background);
        }
        jade(x, y + offset, size, frame);
        if (frame.slogan_alpha) {
            centered_text(YUANXIANGOS_PRODUCT_SLOGAN, y + size + 12,
                Motion::mix(background, Motion::SloganColor, frame.slogan_alpha));
        }
        if (status_ && (failed_ || frame.background_alpha == 255)) {
            centered_text(status_, status_y, failed_ ? 0xd6a095u : 0xb0b9a9u);
        }
        if (full) VGA::swap_buffers();
        else {
            VGA::present_rect(0, region_top, width, region_bottom - region_top);
            VGA::present_rect(0, status_y, width, height - status_y);
        }
        previous_background_ = background;
        previous_frame_ = frame;
        painted_status_ = status_;
        painted_ = true;
        if (frame_count_ < 128) {
            frame_times_[frame_count_] = previous_ms_;
            frame_history_[frame_count_] = frame;
        }
        ++frame_count_;
    }

public:
    void begin(bool graphical, bool reduced_motion = false) {
        active_ = graphical && VGA::ready();
        if (!active_) return;
        const bool timed = clock_.initialize();
        motion_allowed_ = !reduced_motion && VGA::true_color();
        static_mode_ = !motion_allowed_ || !timed;
        failed_ = painted_ = false;
        previous_ms_ = 0;
        status_ = painted_status_ = nullptr;
        // Until a real time source is available, retain the initial black
        // composition. Avoid showing a final logo and then restarting it.
        draw(motion_allowed_ ? Motion::sample(0) : Motion::static_frame());
    }

    void step(const char* observed_status = nullptr) {
        if (!active_ || failed_) return;
        ++checkpoint_count_;
        if (observed_status) status_ = observed_status;
        if (motion_allowed_) {
            clock_.observe_early_ticks();
            if (clock_.available()) static_mode_ = false;
        }
        if (static_mode_) {
            // Do not redraw identical black frames while awaiting a clock.
            if (!motion_allowed_ && status_ != painted_status_) draw(Motion::static_frame());
            return;
        }
        const uint64_t now = clock_.milliseconds();
        if (now >= last_checkpoint_ms_ && now - last_checkpoint_ms_ > largest_gap_ms_) {
            largest_gap_ms_ = now - last_checkpoint_ms_;
            largest_gap_start_ms_ = last_checkpoint_ms_;
            largest_gap_status_ = last_checkpoint_status_;
        }
        last_checkpoint_ms_ = now;
        last_checkpoint_status_ = status_;
        if (!Motion::frame_due(now, previous_ms_)) return;
        const auto frame = Motion::sample(now);
        previous_ms_ = now;
        if (painted_ && frame.background_alpha == previous_frame_.background_alpha &&
            frame.jade_alpha == previous_frame_.jade_alpha &&
            frame.slogan_alpha == previous_frame_.slogan_alpha &&
            frame.offset_y == previous_frame_.offset_y &&
            frame.angle == previous_frame_.angle && status_ == painted_status_) return;
        draw(frame);
    }

    void runtime_clock_ready() {
        if (!active_ || failed_) return;
        clock_.use_runtime_clock();
        if (motion_allowed_ && clock_.available()) static_mode_ = false;
    }

    void failure(const char* observed_error) {
        if (!active_ || failed_) return;
        failed_ = true;
        status_ = observed_error;
        // Freeze the actual last frame instead of jumping to a later phase.
        // Ensure diagnostics remain readable even during the black phase.
        draw(painted_ ? previous_frame_ : Motion::static_frame());
    }

    uint32_t frame_count() const { return frame_count_; }
    uint64_t elapsed_ms() { return active_ ? clock_.milliseconds() : previous_ms_; }
    bool early_counter_available() const { return active_ && clock_.early_counter_available(); }

    void finish() {
        if (!active_) return;
        previous_ms_ = clock_.milliseconds();
        active_ = false;
        report_handoff();
    }
};

}
#endif
