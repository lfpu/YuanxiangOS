#ifndef YUANXIANGOS_USER_GUI_H
#define YUANXIANGOS_USER_GUI_H

#include "gui_ipc.h"
#include "user_manifest.h"

namespace YuanxiangOS {
namespace UserGUI {
namespace U = UserABI;

// User-space command buffer. No kernel objects or kernel pointers.
class Canvas {
    U::DrawCommand commands_[U::DrawCommandCapacity];
    uint32_t count_;
    bool invalid_;

    bool add(U::DrawOp op, int32_t x, int32_t y, int32_t w, int32_t h,
             int32_t radius, uint32_t color, const char* text) {
        if (invalid_ || count_ >= U::DrawCommandCapacity) {
            invalid_ = true;
            return false;
        }
        auto& c = commands_[count_];
        c.op = static_cast<uint32_t>(op);
        c.x = x; c.y = y; c.width = w; c.height = h;
        c.radius = radius; c.color = color;
        uint32_t n = 0;
        if (text) {
            while (n < U::DrawTextCapacity - 1u && text[n]) {
                c.text[n] = text[n]; ++n;
            }
            if (text[n]) { invalid_ = true; return false; }
        }
        while (n < U::DrawTextCapacity) c.text[n++] = 0;
        ++count_;
        return true;
    }

public:
    void begin() { count_ = 0; invalid_ = false; }
    bool fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
        return add(U::DrawOp::FillRect, x, y, w, h, 0, color, nullptr);
    }
    bool draw_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
        return add(U::DrawOp::DrawRect, x, y, w, h, 0, color, nullptr);
    }
    bool rounded_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius, uint32_t color) {
        return add(U::DrawOp::FillRoundedRect, x, y, w, h, radius, color, nullptr);
    }
    bool text(int32_t x, int32_t y, const char* value, uint32_t color) {
        return add(U::DrawOp::DrawText, x, y, 0, 0, 0, color, value);
    }
    bool line(int32_t x, int32_t y, int32_t x2, int32_t y2, uint32_t color) {
        return add(U::DrawOp::DrawLine, x, y, x2, y2, 0, color, nullptr);
    }
    int32_t submit(const U::ClientInfo& client) const {
        if (invalid_ || !count_) return U::InvalidArgument;
        return U::submit_draw_commands(client.window, client.generation, commands_, count_);
    }
};

inline bool contains(int32_t x, int32_t y, int32_t left, int32_t top,
                     int32_t width, int32_t height) {
    return width > 0 && height > 0 && x >= left && y >= top &&
           static_cast<int64_t>(x) - left < width && static_cast<int64_t>(y) - top < height;
}

inline bool log(const char* text, uint32_t bytes) {
    if (!text) return false;
    for (uint32_t attempt = 0; bytes && attempt < 64; ++attempt) {
        const uint32_t chunk = bytes > U::MaxLogBytes ? U::MaxLogBytes : bytes;
        const int32_t written = U::write_log(text, chunk);
        if (written < 0 || static_cast<uint32_t>(written) > chunk) return false;
        text += written;
        bytes -= static_cast<uint32_t>(written);
        if (bytes) U::yield();
    }
    return bytes == 0;
}

// All callbacks execute in the application's own Ring 3 address space.
struct Callbacks {
    bool (*start)(const U::ClientInfo&);
    bool (*event)(const U::Event&);
    void (*draw)(Canvas&, const U::ClientInfo&);
    // Optional periodic callback. Existing applications retain event-driven waits.
    bool (*idle)() = nullptr;
    uint32_t idle_ticks = 100;
    bool (*idle_needed)() = nullptr;
};

[[noreturn]] inline void run(const Callbacks& callbacks, Canvas& canvas) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    if ((cs & 3u) != 3u || U::abi_version() != U::Version || !U::pid() || !callbacks.draw)
        U::exit(100);
    U::ClientInfo client = {};
    if (U::client_info(client) != 0 || !client.window) U::exit(101);
    if (callbacks.start && !callbacks.start(client)) U::exit(102);
    bool dirty = true;
    bool first_frame = true;
    for (;;) {
        for (uint32_t i = 0; i < U::EventQueueCapacity; ++i) {
            U::Event event = {};
            const int32_t result = U::receive_event(event);
            if (result == U::WouldBlock) break;
            if (result != 0) U::exit(103);
            if (event.window != client.window) continue;
            if (event.type == static_cast<uint32_t>(U::EventType::Draw) ||
                event.type == static_cast<uint32_t>(U::EventType::Resize) ||
                event.type == static_cast<uint32_t>(U::EventType::Restored) ||
                event.type == static_cast<uint32_t>(U::EventType::Maximized)) dirty = true;
            if (callbacks.event && callbacks.event(event)) dirty = true;
        }
        if (dirty) {
            U::ClientInfo latest = {};
            if (U::client_info(latest) != 0 || latest.window != client.window) U::exit(104);
            client = latest;
            if ((client.state == 1u || client.state == 3u) && client.width > 0 && client.height > 0) {
                canvas.begin();
                callbacks.draw(canvas, client);
                const int32_t result = canvas.submit(client);
                if (result == 0) {
                    dirty = false;
                    if (first_frame) {
                        const char marker[] = "[SDK] FIRST FRAME PASS\r\n";
                        if (!log(marker, sizeof(marker) - 1u)) U::exit(106);
                        first_frame = false;
                    }
                } else if (result != U::WouldBlock) U::exit(105);
            } else {
                // A restored or resized client receives a fresh Draw event.
                dirty = false;
            }
        }
        if (!dirty && callbacks.idle && (!callbacks.idle_needed || callbacks.idle_needed())) {
            // Sleep instead of busy polling; periodic applications opt in explicitly.
            const uint32_t interval = callbacks.idle_ticks ? callbacks.idle_ticks : 1u;
            if (U::sleep_ticks(interval) != 0) U::exit(108);
            if (callbacks.idle()) dirty = true;
            continue;
        }
        if (!dirty) {
            const int32_t result = U::wait_event();
            if (result == 0) continue;
            // Keep this SDK usable on older kernels advertising the same ABI.
            if (result != U::NotImplemented) U::exit(107);
        }
        U::yield();
    }
}

}
}
#endif
