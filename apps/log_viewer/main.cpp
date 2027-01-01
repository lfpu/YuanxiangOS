#include <yuanxiangos/user_gui.h>
#include <yuanxiangos/log_client.h>
#include <yuanxiangos/system_brand.h>

namespace U = YuanxiangOS::UserABI;
namespace G = YuanxiangOS::UserGUI;
namespace L = U::Log;
using Client = YuanxiangOS::Management::LogClient;

YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {
    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,
    20, U::ShowInLauncher | U::Minimizable | U::Maximizable,
    900, 480, 420, 260, "Log Viewer", YUANXIANGOS_PRODUCT_NAME " Log Viewer",
    U::ApplicationType::Gui, U::GuiMode, U::LaunchPolicy::SingleInstance,
    0, 0, 0, "log-viewer", {}
};

namespace {
G::Canvas canvas;
L::Record records[L::Capacity]{};
uint32_t count = 0, source = 0, level = 0, offset = 0, visible = 1;
uint64_t cursor = 0;
bool follow = true, gap = false;
bool dragging = false;
int bar_x = 0, bar_height = 0, thumb_y = 0, thumb_height = 0, grab = 0;
int32_t status = 0;
char search[48]{};
unsigned search_length = 0;
uint32_t filtered[L::Capacity]{};
uint32_t filtered_count = 0;

char lower(char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }
bool matches(const char* text) {
    if (!search_length) return true;
    for (; *text; ++text) {
        unsigned i = 0;
        while (i < search_length && text[i] && lower(text[i]) == lower(search[i])) ++i;
        if (i == search_length) return true;
    }
    return false;
}
void filter() {
    filtered_count = 0;
    for (uint32_t i = 0; i < count; ++i) {
        char row[192]; Client::format(records[i], row);
        if (matches(row)) filtered[filtered_count++] = i;
    }
    const uint32_t maximum = filtered_count > visible ? filtered_count - visible : 0;
    if (follow) offset = maximum;
    else if (offset > maximum) offset = maximum;
}
void refresh(bool reset) {
    if (reset) { cursor = 0; count = 0; offset = 0; gap = false; }
    uint64_t ceiling = 0;
    for (unsigned batch = 0; batch <= L::Capacity / L::PageCapacity; ++batch) {
        L::Page page{};
        status = Client::read(cursor, source, level, page);
        if (status) break;
        if (!batch) ceiling = page.newest_sequence;
        if (page.gap) gap = true;
        uint32_t expired = 0;
        while (expired < count && records[expired].sequence < page.oldest_sequence) ++expired;
        if (expired) {
            for (uint32_t i = expired; i < count; ++i) records[i - expired] = records[i];
            count -= expired;
        }
        for (uint32_t i = 0; i < page.count; ++i) {
            if (page.records[i].sequence > ceiling) break;
            if (count == L::Capacity) {
                for (uint32_t j = 1; j < count; ++j) records[j - 1] = records[j];
                --count;
            }
            records[count++] = page.records[i];
        }
        cursor = page.next_sequence > ceiling ? ceiling : page.next_sequence;
        if (!page.more || cursor >= ceiling) break;
    }
    filter();
}
bool idle() {
    static uint32_t last_refresh = 0;
    const uint32_t now = U::ticks();
    if (now - last_refresh < 100u) return false;
    last_refresh = now;
    const uint64_t previous = cursor;
    const int32_t previous_status = status;
    refresh(false);
    return previous != cursor || previous_status != status;
}
bool start(const U::ClientInfo& client) {
    refresh(true);
    if (!status && count) {
        const char marker[] = "[LOG-VIEWER] INITIAL QUERY PASS\r\n";
        G::log(marker, sizeof(marker) - 1);
    }
    // An inspection-only application must never acquire service control.
    if (U::invoke(U::Call::ServiceControl, 0, 2) == U::PermissionDenied) {
        const char marker[] = "[LOG-VIEWER] SERVICE CONTROL DENIED PASS\r\n";
        G::log(marker, sizeof(marker) - 1);
    }
    return client.window != 0;
}
void scroll(int delta) {
    follow = false;
    const int maximum = filtered_count > visible ? static_cast<int>(filtered_count - visible) : 0;
    int next = static_cast<int>(offset) + delta;
    if (next < 0) next = 0;
    if (next > maximum) next = maximum;
    offset = static_cast<uint32_t>(next);
}
bool event(const U::Event& e) {
    const auto type = static_cast<U::EventType>(e.type);
    if (type == U::EventType::FocusGained || type == U::EventType::Restored) { refresh(false); return true; }
    if (type == U::EventType::MouseUp || type == U::EventType::PointerCancel ||
        type == U::EventType::FocusLost || type == U::EventType::Resize ||
        type == U::EventType::Minimized) dragging = false;
    if (type == U::EventType::MouseDown && (e.buttons & 1u) &&
        bar_height > thumb_height && e.x >= bar_x - 5 && e.x <= bar_x + 10 &&
        e.y >= 86 && e.y < 86 + bar_height) {
        if (e.y >= thumb_y && e.y < thumb_y + thumb_height) {
            dragging = true; grab = e.y - thumb_y;
        } else scroll(e.y < thumb_y ? -static_cast<int>(visible) : static_cast<int>(visible));
        return true;
    }
    if (type == U::EventType::MouseMove && dragging) {
        if (!(e.buttons & 1u) || bar_height <= thumb_height || filtered_count <= visible) {
            dragging = false; return false;
        }
        int pos = e.y - grab - 86;
        const int travel = bar_height - thumb_height;
        if (pos < 0) pos = 0;
        if (pos > travel) pos = travel;
        follow = false;
        offset = static_cast<uint32_t>(pos) * (filtered_count - visible) / static_cast<uint32_t>(travel);
        return true;
    }
    if (type == U::EventType::MouseWheel) {
        const int steps = static_cast<int>(e.action_id > 127 ? 127 : e.action_id);
        scroll((e.key == 1 ? -3 : 3) * steps); return true;
    }
    if (type == U::EventType::MouseDown && (e.buttons & 1u) && e.y >= 12 && e.y < 44) {
        if (e.x >= 12 && e.x < 84) refresh(false);
        else if (e.x >= 88 && e.x < 176) { level = (level + 1) % 5; refresh(true); }
        else if (e.x >= 180 && e.x < 300) { source = (source + 1) % 11; refresh(true); }
        else if (e.x >= 304 && e.x < 400) { follow = !follow; filter(); }
        else return false;
        return true;
    }
    if (type != U::EventType::KeyDown) return false;
    if (e.key == 13 || e.key == 10) { refresh(false); return true; }
    if (e.key == 128) { scroll(-1); return true; }
    if (e.key == 129) { scroll(1); return true; }
    if (e.key == 135 || e.key == 133) { scroll(-static_cast<int>(visible)); return true; }
    if (e.key == 136 || e.key == 134) { scroll(static_cast<int>(visible)); return true; }
    if (e.key == 27) { search_length = 0; search[0] = 0; filter(); return true; }
    if (e.key == 8 || e.key == 127) {
        if (search_length) search[--search_length] = 0;
        filter(); return true;
    }
    if (e.key >= 32 && e.key <= 126 && search_length < sizeof(search) - 1) {
        search[search_length++] = static_cast<char>(e.key); search[search_length] = 0;
        filter(); return true;
    }
    return false;
}
void button(G::Canvas& c, int x, int width, const char* label, bool active = false) {
    c.rounded_rect(x, 12, width, 32, 6, active ? 0x397BD9u : 0x303C4Du);
    c.text(x + 8, 21, label, 0xFFFFFFu);
}
void draw(G::Canvas& c, const U::ClientInfo& client) {
    c.fill_rect(0, 0, client.width, client.height, 0x141820u);
    bar_height = 0;
    if (client.width < 420 || client.height < 140) return;
    button(c, 12, 72, "Refresh");
    button(c, 88, 88, Client::level_name(level), level != 0);
    button(c, 180, 120, Client::source_name(source), source != 0);
    button(c, 304, 96, follow ? "Tail: ON" : "Tail: OFF", follow);
    c.text(12, 53, "Search:", 0xAAB6C5u);
    c.text(80, 53, search_length ? search : "Type to filter", 0xDCE3EBu);
    c.fill_rect(12, 76, client.width - 24, 1, 0x303C4Du);
    if (status) {
        c.text(12, 92, status == U::PermissionDenied ? "Log access denied" : "Log query unavailable", 0xF87171u);
        return;
    }
    visible = static_cast<uint32_t>((client.height - 112) / 20);
    // Reserve draw commands for controls and the scrollbar. Each row
    // may need up to three text commands on a wide display.
    if (visible > 15) visible = 15;
    if (!visible) visible = 1;
    filter();
    if (!filtered_count) c.text(12, 92, "No matching log records", 0xAAB6C5u);
    for (uint32_t i = 0; i < visible && offset + i < filtered_count; ++i) {
        const auto& record = records[filtered[offset + i]];
        char row[192]; Client::format(record, row);
        const unsigned columns = static_cast<unsigned>((client.width - 32) / 8);
        unsigned length = 0;
        while (row[length]) ++length;
        if (length > columns) length = columns;
        row[length] = 0;
        const uint32_t color = record.level == 4 ? 0xF87171u : record.level == 3 ? 0xFBBF24u : record.level == 1 ? 0x94A3B8u : 0xDCE3EBu;
        // The GUI wire protocol permits only 63 characters per text command.
        // Split the row into adjacent commands instead of dropping its suffix.
        for (unsigned pos = 0; pos < length; pos += U::DrawTextCapacity - 1) {
            char segment[U::DrawTextCapacity]{};
            unsigned n = 0;
            while (n < sizeof(segment) - 1 && pos + n < length) {
                segment[n] = row[pos + n];
                ++n;
            }
            c.text(12 + static_cast<int>(pos * 8), 86 + static_cast<int>(i) * 20, segment, color);
        }
    }
    if (filtered_count > visible) {
        const int height = static_cast<int>(visible * 20);
        int thumb = height * static_cast<int>(visible) / static_cast<int>(filtered_count);
        if (thumb < 10) thumb = 10;
        const int y = 86 + (height - thumb) * static_cast<int>(offset) / static_cast<int>(filtered_count - visible);
        bar_x = client.width - 10;
        bar_height = height;
        thumb_y = y;
        thumb_height = thumb;
        c.fill_rect(bar_x, 86, 5, height, 0x303C4Du);
        c.rounded_rect(client.width - 10, y, 5, thumb, 2, 0x748294u);
    }
    c.text(12, client.height - 22, gap ? "Older records overwritten | Enter: refresh" : "Enter: refresh | Esc: clear search | Wheel: scroll", 0xAAB6C5u);
}
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    const G::Callbacks callbacks = {start, event, draw, idle, 5};
    G::run(callbacks, canvas);
}
