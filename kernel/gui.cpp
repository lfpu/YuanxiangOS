// kernel/gui.cpp
#include "gui.h"
#include "vga.h"
#include "mouse.h"
#include "keyboard.h"
#include "fs.h"

static char text_buf[128];
static int text_len = 0;
static int last_mx = -1, last_my = -1;
static bool need_redraw = true;
static bool start_menu_open = false;
static bool files_app_open = false;
static bool last_left_btn = false;
static int tick_counter = 0;
static const FS::Entry* current_dir = nullptr;
static const FS::Entry* current_path[8];
static int current_depth = 0;
static const FS::Entry* dir_entries[32];
static int dir_entry_count = 0;
static int selected_index = -1;
static const FS::Entry* opened_file = nullptr;

static int str_len(const char* s) {
    int n = 0; while (s[n]) n++; return n;
}

static void fs_change_directory(const FS::Entry* dir) {
    if (!dir || !FS::is_directory(dir)) return;
    if (current_depth < 0) current_depth = 0;
    if (current_depth >= 8) current_depth = 7;
    current_path[current_depth++] = dir;
    current_dir = dir;
    dir_entry_count = FS::list(current_dir, dir_entries, 32);
    selected_index = -1;
    opened_file = nullptr;
}

static void fs_go_back() {
    if (current_depth <= 1) return;
    current_depth--;
    current_dir = current_path[current_depth - 1];
    dir_entry_count = FS::list(current_dir, dir_entries, 32);
    selected_index = -1;
    opened_file = nullptr;
}

static const char* fs_build_path(char* out, int max_len) {
    if (!out || max_len <= 0) return "";
    int pos = 0;
    if (current_depth <= 0) {
        if (pos < max_len - 1) out[pos++] = '/';
    } else {
        for (int i = 0; i < current_depth; i++) {
            const char* name = FS::get_name(current_path[i]);
            if (i == 0) {
                if (pos < max_len - 1) out[pos++] = '/';
                continue;
            }
            for (int j = 0; name[j] && pos < max_len - 1; j++) {
                out[pos++] = name[j];
            }
            if (i < current_depth - 1 && pos < max_len - 1) out[pos++] = '/';
        }
    }
    out[pos] = '\0';
    return out;
}

static int format_uint(uint32_t value, char* buffer, int max_len) {
    if (!buffer || max_len <= 0) return 0;
    int pos = 0;
    if (value == 0) {
        if (max_len > 1) {
            buffer[pos++] = '0';
        }
        buffer[pos] = '\0';
        return pos;
    }
    char temp[16];
    int len = 0;
    while (value > 0 && len < (int)sizeof(temp)) {
        temp[len++] = '0' + (value % 10);
        value /= 10;
    }
    for (int i = len - 1; i >= 0 && pos < max_len - 1; i--) {
        buffer[pos++] = temp[i];
    }
    buffer[pos] = '\0';
    return pos;
}

void GUI::draw_wrapped_text(int x, int y, int w, const char* text, uint8_t color) {
    if (!text) return;
    int max_chars = w / 8;
    int line = 0;
    int index = 0;
    char buffer[64];

    while (text[index]) {
        int count = 0;
        while (text[index] && text[index] != '\n' && count < max_chars) {
            buffer[count++] = text[index++];
        }
        buffer[count] = '\0';
        VGA::draw_string(x, y + line * 12, buffer, color);
        line++;
        if (text[index] == '\n') {
            index++;
        }
    }
}

static void fs_open_root() {
    current_depth = 0;
    fs_change_directory(FS::root());
}

void GUI::draw_files_app(int x, int y, int w, int h) {
    GUI::draw_window(x, y, w, h, "Files", true);

    int panel_x = x + 16;
    int panel_y = y + 34;
    int panel_w = 220;
    int panel_h = h - 54;

    VGA::fill_rect(panel_x, panel_y, panel_w, panel_h, Color::BTN_FACE);
    VGA::draw_rect(panel_x, panel_y, panel_w, panel_h, Color::BORDER_DARK);

    char path_text[128];
    fs_build_path(path_text, sizeof(path_text));
    VGA::draw_string(panel_x + 8, panel_y + 8, "Path:", Color::BLACK);
    VGA::draw_string(panel_x + 52, panel_y + 8, path_text, Color::TEXT_GRAY);

    if (current_depth > 1) {
        int button_x = panel_x + 8;
        int button_y = panel_y + 28;
        VGA::fill_rect(button_x, button_y, 80, 18, Color::MACOS_BLUE);
        VGA::draw_rect(button_x, button_y, 80, 18, Color::BORDER_DARK);
        VGA::draw_string(button_x + 12, button_y + 4, "Back", Color::WHITE);
    }

    int list_x = panel_x + 8;
    int list_y = panel_y + 56;
    for (int i = 0; i < dir_entry_count; i++) {
        const FS::Entry* entry = dir_entries[i];
        int entry_y = list_y + i * 20;
        bool hover = point_in_rect(last_mx, last_my, list_x - 4, entry_y - 2, panel_w - 16, 18);
        uint8_t bg = hover ? Color::ACCENT : Color::BTN_FACE;
        if (i == selected_index) bg = Color::MENU_HI;
        if (hover || i == selected_index) VGA::fill_rect(list_x - 4, entry_y - 2, panel_w - 16, 18, bg);
        uint8_t icon_color = entry->is_directory ? Color::ICON_GREEN : Color::ICON_BLUE;
        VGA::draw_char(list_x, entry_y, entry->is_directory ? 'D' : 'F', icon_color);
        VGA::draw_string(list_x + 16, entry_y, FS::get_name(entry), Color::BLACK);
        if (!entry->is_directory) {
            char size_text[32];
            uint32_t size = entry->size;
            if (size >= 1024) {
                uint32_t kb = (size + 512) / 1024;
                int len = format_uint(kb, size_text, sizeof(size_text));
                if (len > 0 && len < (int)sizeof(size_text) - 3) {
                    size_text[len++] = 'K';
                    size_text[len++] = 'B';
                    size_text[len] = '\0';
                }
            } else {
                int len = format_uint(size, size_text, sizeof(size_text));
                if (len > 0 && len < (int)sizeof(size_text) - 7) {
                    size_text[len++] = ' ';
                    size_text[len++] = 'b';
                    size_text[len++] = 'y';
                    size_text[len++] = 't';
                    size_text[len++] = 'e';
                    size_text[len++] = 's';
                    size_text[len] = '\0';
                }
            }
            VGA::draw_string(list_x + 8 + str_len(FS::get_name(entry)) * 8 + 8, entry_y, size_text, Color::TEXT_GRAY);
        }
    }

    int content_x = panel_x + panel_w + 16;
    int content_y = panel_y;
    int content_w = w - (panel_w + 48);
    int content_h = panel_h;

    VGA::fill_rect(content_x, content_y, content_w, content_h, Color::WIN_BG);
    VGA::draw_rect(content_x, content_y, content_w, content_h, Color::BORDER_DARK);

    if (opened_file) {
        VGA::draw_string(content_x + 8, content_y + 8, FS::get_name(opened_file), Color::DARK_BLUE);
        VGA::draw_hline(content_x + 8, content_y + 20, content_w - 16, Color::BTN_SHADOW);
        GUI::draw_wrapped_text(content_x + 8, content_y + 32, content_w - 16, (const char*)opened_file->data, Color::BLACK);
    } else {
        VGA::draw_string(content_x + 8, content_y + 8, "Select a file to view its contents.", Color::TEXT_GRAY);
    }
}

void GUI::init() {
    text_buf[0] = '\0';
    text_len = 0;
    need_redraw = true;
    start_menu_open = false;
    files_app_open = false;
    fs_open_root();
}

// ===== 桌面 =====
void GUI::draw_desktop() {
    int W = VGA::width();
    int H = VGA::height();
    int taskbar_h = 32;

    // 渐变背景
    for (int y = 0; y < H - taskbar_h; y++) {
        uint8_t c;
        int zone = y * 5 / (H - taskbar_h);
        switch (zone) {
            case 0: c = Color::DESKTOP_BG1; break;
            case 1: c = Color::GRADIENT1; break;
            case 2: c = Color::GRADIENT2; break;
            case 3: c = Color::GRADIENT3; break;
            default: c = Color::GRADIENT4; break;
        }
        VGA::draw_hline(0, y, W, c);
    }

    draw_desktop_icons();
    draw_taskbar();

    if (files_app_open) {
        draw_files_app(80, 40, 560, 360);
    } else {
        // 主窗口居中
        int win_w = 420, win_h = 300;
        int win_x = (W - win_w) / 2;
        int win_y = (H - taskbar_h - win_h) / 2;
        draw_window(win_x, win_y, win_w, win_h, "GraphOS Terminal", true);

    // 窗口内容
    int cx = win_x + 8;
    int cy = win_y + 28;

    VGA::draw_string(cx, cy, "Welcome to GraphOS v0.2!", Color::DARK_BLUE);
    cy += 16;
    VGA::draw_string(cx, cy, "A tiny graphical operating system", Color::TEXT_GRAY);
    cy += 12;
    VGA::draw_string(cx, cy, "written entirely in C++ and x86 ASM.", Color::TEXT_GRAY);
    cy += 24;

    // 信息面板
    VGA::fill_rect(cx, cy, win_w - 16, 70, Color::BTN_FACE);
    VGA::draw_rect(cx, cy, win_w - 16, 70, Color::BTN_SHADOW);
    VGA::draw_string(cx + 8, cy + 6, "System Information:", Color::BLACK);
    VGA::draw_string(cx + 8, cy + 22, "Resolution: 640 x 480 x 256 colors", Color::TEXT_GRAY);
    VGA::draw_string(cx + 8, cy + 36, "Mode: VESA VBE (via GRUB Multiboot)", Color::TEXT_GRAY);
    VGA::draw_string(cx + 8, cy + 50, "Input: PS/2 Keyboard + Mouse", Color::TEXT_GRAY);
    cy += 80;

    // 分隔线
    VGA::draw_hline(cx, cy, win_w - 16, Color::BTN_SHADOW);
    VGA::draw_hline(cx, cy + 1, win_w - 16, Color::BTN_LIGHT);
    cy += 10;

    // 输入提示
    VGA::draw_string(cx, cy, "> Input:", Color::DARK_GRAY);
    cy += 14;

    // 文本框
    draw_textbox(cx, cy, win_w - 16, 18, text_buf, true);
    cy += 26;

    // 按钮
    int mx = Mouse::get_x();
    int my = Mouse::get_y();
    int btn_x = cx + win_w - 16 - 136;
    bool over_ok = point_in_rect(mx, my, btn_x, cy, 64, 22);
    bool over_clr = point_in_rect(mx, my, btn_x + 70, cy, 64, 22);
    draw_button_3d(btn_x, cy, 64, 22, "OK", over_ok && Mouse::left_button());
    draw_button_3d(btn_x + 70, cy, 64, 22, "Clear", over_clr && Mouse::left_button());

    // 状态栏
    int sb_y = win_y + win_h - 18;
    VGA::fill_rect(win_x + 2, sb_y, win_w - 4, 16, Color::BTN_FACE);
    VGA::draw_hline(win_x + 2, sb_y, win_w - 4, Color::BTN_SHADOW);
    VGA::draw_string(win_x + 8, sb_y + 4, "Ready | GraphOS v0.2 | 640x480", Color::TEXT_GRAY);
    }

    if (start_menu_open) draw_start_menu();

    VGA::draw_cursor(Mouse::get_x(), Mouse::get_y());
}

// ===== 任务栏 =====
void GUI::draw_taskbar() {
    int W = VGA::width();
    int H = VGA::height();
    int ty = H - 32;

    VGA::draw_hline(0, ty, W, Color::BTN_LIGHT);
    VGA::fill_rect(0, ty + 1, W, 31, Color::BTN_FACE);

    int mx = Mouse::get_x();
    int my = Mouse::get_y();

    // 开始按钮
    bool over_start = point_in_rect(mx, my, 3, ty + 3, 60, 26);
    if (start_menu_open || (over_start && Mouse::left_button())) {
        VGA::fill_rect(3, ty + 3, 60, 26, Color::BTN_SHADOW);
        VGA::draw_hline(3, ty + 3, 60, Color::BORDER_DARK);
        VGA::draw_vline(3, ty + 3, 26, Color::BORDER_DARK);
        VGA::fill_rect(7, ty + 8, 14, 14, Color::ICON_GREEN);
        VGA::draw_rect(7, ty + 8, 14, 14, Color::GREEN);
        VGA::draw_string(8, ty + 10, "G", Color::WHITE);
        VGA::draw_string(25, ty + 10, "Start", Color::WHITE);
    } else {
        VGA::fill_rect(3, ty + 3, 60, 26, Color::BTN_FACE);
        VGA::draw_hline(3, ty + 3, 60, Color::BTN_LIGHT);
        VGA::draw_vline(3, ty + 3, 26, Color::BTN_LIGHT);
        VGA::draw_hline(3, ty + 28, 60, Color::BTN_SHADOW);
        VGA::draw_vline(62, ty + 3, 26, Color::BTN_SHADOW);
        VGA::fill_rect(7, ty + 8, 14, 14, Color::ICON_GREEN);
        VGA::draw_rect(7, ty + 8, 14, 14, Color::GREEN);
        VGA::draw_string(8, ty + 10, "G", Color::WHITE);
        VGA::draw_string(25, ty + 10, "Start", Color::BLACK);
    }

    // 分隔
    VGA::draw_vline(68, ty + 4, 24, Color::BTN_SHADOW);
    VGA::draw_vline(69, ty + 4, 24, Color::BTN_LIGHT);

    // 活动窗口按钮
    VGA::fill_rect(74, ty + 4, 180, 24, Color::BTN_FACE);
    VGA::draw_hline(74, ty + 4, 180, Color::BTN_SHADOW);
    VGA::draw_vline(74, ty + 4, 24, Color::BTN_SHADOW);
    VGA::draw_hline(74, ty + 27, 180, Color::BTN_LIGHT);
    VGA::draw_vline(253, ty + 4, 24, Color::BTN_LIGHT);
    VGA::draw_string(80, ty + 11, "GraphOS Terminal", Color::BLACK);

    // 系统托盘
    VGA::draw_vline(W - 100, ty + 4, 24, Color::BTN_SHADOW);
    VGA::draw_vline(W - 99, ty + 4, 24, Color::BTN_LIGHT);
    VGA::fill_rect(W - 98, ty + 3, 98, 26, Color::BTN_FACE);

    draw_clock();
}

// ===== 开始菜单 =====
void GUI::draw_start_menu() {
    int mx = Mouse::get_x();
    int my = Mouse::get_y();
    int H = VGA::height();
    int menu_x = 3;
    int menu_y = H - 32 - 180;
    int menu_w = 200;
    int menu_h = 180;

    // 阴影
    VGA::fill_rect(menu_x + 3, menu_y + 3, menu_w, menu_h, Color::SHADOW);

    // 背景
    VGA::fill_rect(menu_x, menu_y, menu_w, menu_h, Color::BTN_FACE);
    VGA::draw_hline(menu_x, menu_y, menu_w, Color::BTN_LIGHT);
    VGA::draw_vline(menu_x, menu_y, menu_h, Color::BTN_LIGHT);
    VGA::draw_hline(menu_x, menu_y + menu_h - 1, menu_w, Color::BTN_SHADOW);
    VGA::draw_vline(menu_x + menu_w - 1, menu_y, menu_h, Color::BTN_SHADOW);

    // 左侧蓝条
    VGA::fill_rect(menu_x + 1, menu_y + 1, 24, menu_h - 2, Color::TITLE_BLUE);
    const char* side = "GraphOS";
    for (int i = 0; side[i]; i++) {
        VGA::draw_char(menu_x + 8, menu_y + 12 + i * 14, side[i], Color::WHITE);
    }

    // 菜单项
    struct MenuItem { const char* text; uint8_t icon; };
    MenuItem items[] = {
        {"Terminal",    Color::ICON_BLUE},
        {"Notepad",     Color::ICON_YELLOW},
        {"Calculator",  Color::LIGHT_CYAN},
        {"About",       Color::ICON_GREEN},
        {"--------",    Color::BTN_SHADOW},
        {"Shutdown",    Color::RED},
    };
    int count = 6;

    for (int i = 0; i < count; i++) {
        int iy = menu_y + 8 + i * 26;
                bool hover = point_in_rect(mx, my, menu_x + 28, iy, menu_w - 32, 24);

        // 分隔线
        if (items[i].text[0] == '-') {
            VGA::draw_hline(menu_x + 28, iy + 12, menu_w - 32, Color::BTN_SHADOW);
            VGA::draw_hline(menu_x + 28, iy + 13, menu_w - 32, Color::BTN_LIGHT);
            continue;
        }

        if (hover) {
            VGA::fill_rect(menu_x + 28, iy, menu_w - 32, 24, Color::ACCENT);
            VGA::fill_rect(menu_x + 32, iy + 5, 14, 14, items[i].icon);
            VGA::draw_rect(menu_x + 32, iy + 5, 14, 14, Color::WHITE);
            VGA::draw_string(menu_x + 52, iy + 8, items[i].text, Color::WHITE);
        } else {
            VGA::fill_rect(menu_x + 28, iy, menu_w - 32, 24, Color::BTN_FACE);
            VGA::fill_rect(menu_x + 32, iy + 5, 14, 14, items[i].icon);
            VGA::draw_rect(menu_x + 32, iy + 5, 14, 14, Color::BTN_SHADOW);
            VGA::draw_string(menu_x + 52, iy + 8, items[i].text, Color::BLACK);
        }
    }

    // 底部版本信息
    VGA::draw_hline(menu_x + 28, menu_y + menu_h - 24, menu_w - 32, Color::BTN_SHADOW);
    VGA::draw_hline(menu_x + 28, menu_y + menu_h - 23, menu_w - 32, Color::BTN_LIGHT);
    VGA::draw_string(menu_x + 32, menu_y + menu_h - 16, "GraphOS v0.2", Color::TEXT_GRAY);
}

// ===== 窗口 =====
void GUI::draw_window(int x, int y, int w, int h, const char* title, bool active) {
    // 使用 macOS 风格的圆角矩形和阴影
    VGA::draw_shadow(x, y, w, h, 2, Color::SHADOW);
    VGA::fill_rounded_rect(x, y, w, h, 6, active ? Color::MACOS_BG_LIGHT : Color::BTN_FACE);

    // 标题栏 - 使用渐变效果
    if (active) {
        VGA::fill_gradient_v(x + 2, y + 2, w - 4, 24, Color::MACOS_BLUE, Color::SKY_BLUE);
    } else {
        VGA::fill_rect(x + 2, y + 2, w - 4, 24, Color::MACOS_GRAY);
    }

    // 标题文字
    VGA::draw_string(x + 26, y + 8, title, active ? Color::WHITE : Color::TEXT_GRAY);

    int mx = Mouse::get_x();
    int my = Mouse::get_y();

    // 关闭按钮 (macOS 红色)
    int bx = x + w - 22;
    int by = y + 6;
    bool over_close = point_in_rect(mx, my, bx, by, 14, 14);
    VGA::fill_circle(bx + 7, by + 7, 7, over_close ? Color::MACOS_RED : Color::CLOSE_RED);
    VGA::draw_circle(bx + 7, by + 7, 7, Color::BORDER_DARK);

    // 最大化按钮 (macOS 绿色)
    bx -= 18;
    bool over_max = point_in_rect(mx, my, bx, by, 14, 14);
    VGA::fill_circle(bx + 7, by + 7, 7, over_max ? Color::MACOS_GREEN : Color::ICON_GREEN);
    VGA::draw_circle(bx + 7, by + 7, 7, Color::BORDER_DARK);

    // 最小化按钮 (macOS 黄色)
    bx -= 18;
    bool over_min = point_in_rect(mx, my, bx, by, 14, 14);
    VGA::fill_circle(bx + 7, by + 7, 7, over_min ? Color::MACOS_YELLOW : Color::ICON_YELLOW);
    VGA::draw_circle(bx + 7, by + 7, 7, Color::BORDER_DARK);
}

// ===== 3D 按钮 =====
void GUI::draw_button_3d(int x, int y, int w, int h, const char* label, bool pressed) {
    // macOS 风格按钮 - 使用圆角和渐变
    if (pressed) {
        VGA::fill_rounded_rect(x, y, w, h, 4, Color::MACOS_BLUE);
        VGA::draw_rounded_rect(x, y, w, h, 4, Color::BORDER_DARK);
        int tx = x + (w - str_len(label) * 8) / 2 + 1;
        int ty = y + (h - 8) / 2 + 1;
        VGA::draw_string(tx, ty, label, Color::WHITE);
    } else {
        VGA::fill_rounded_rect(x, y, w, h, 4, Color::MACOS_GRAY);
        VGA::draw_rounded_rect(x, y, w, h, 4, Color::BORDER_DARK);
        int tx = x + (w - str_len(label) * 8) / 2;
        int ty = y + (h - 8) / 2;
        VGA::draw_string(tx, ty, label, Color::BLACK);
    }
}

// ===== 文本框 =====
void GUI::draw_textbox(int x, int y, int w, int h, const char* text, bool focused) {
    VGA::fill_rect(x, y, w, h, Color::WHITE);
    VGA::draw_hline(x, y, w, Color::BTN_SHADOW);
    VGA::draw_vline(x, y, h, Color::BTN_SHADOW);
    VGA::draw_hline(x + 1, y + 1, w - 2, Color::BORDER_DARK);
    VGA::draw_vline(x + 1, y + 1, h - 2, Color::BORDER_DARK);
    VGA::draw_hline(x, y + h - 1, w, Color::BTN_LIGHT);
    VGA::draw_vline(x + w - 1, y, h, Color::BTN_LIGHT);

    if (text[0]) {
        VGA::draw_string(x + 4, y + 5, text, Color::BLACK);
    }

    if (focused) {
        tick_counter++;
        if ((tick_counter / 10) % 2 == 0) {
            int cx = x + 4 + str_len(text) * 8;
            if (cx < x + w - 6) {
                VGA::draw_vline(cx, y + 3, h - 6, Color::BLACK);
                VGA::draw_vline(cx + 1, y + 3, h - 6, Color::BLACK);
            }
        }
    }
}

// ===== 桌面图标 =====
void GUI::draw_desktop_icons() {
    draw_icon(15, 10, 0, "My PC");
    draw_icon(15, 70, 1, "Files");
    draw_icon(15, 130, 2, "Help");
    draw_icon(15, 190, 3, "Settings");
}

void GUI::draw_icon(int x, int y, uint8_t type, const char* label) {
    int mx = Mouse::get_x();
    int my = Mouse::get_y();
    bool hover = point_in_rect(mx, my, x - 2, y - 2, 52, 56);

    // macOS 风格图标 - 圆形
    uint8_t icon_color;
    switch (type) {
        case 0: icon_color = Color::MACOS_BLUE;   break;
        case 1: icon_color = Color::MACOS_ORANGE; break;
        case 2: icon_color = Color::MACOS_GREEN;  break;
        case 3: icon_color = Color::MACOS_GRAY;   break;
        default: icon_color = Color::DARK_GRAY;   break;
    }

    // 圆形图标背景
    VGA::fill_circle(x + 24, y + 14, 16, icon_color);
    VGA::draw_circle(x + 24, y + 14, 16, hover ? Color::ACCENT : Color::BORDER_DARK);

    // 图标内部符号
    switch (type) {
        case 0: // PC - 电脑
            VGA::fill_rect(x + 16, y + 6, 16, 10, Color::WHITE);
            VGA::draw_rect(x + 16, y + 6, 16, 10, Color::BLACK);
            VGA::draw_hline(x + 20, y + 20, 8, Color::WHITE);
            break;
        case 1: // 文件夹 - Finder
            VGA::fill_rect(x + 14, y + 8, 18, 14, Color::WHITE);
            VGA::draw_rect(x + 14, y + 8, 18, 14, Color::BLACK);
            VGA::fill_rect(x + 16, y + 6, 10, 3, Color::WHITE);
            break;
        case 2: // 帮助 - 问号
            VGA::draw_char(x + 20, y + 10, '?', Color::WHITE);
            break;
        case 3: // 设置 - 齿轮
            VGA::fill_circle(x + 24, y + 14, 6, Color::BLACK);
            // 简单的齿轮图案（十字形）
            VGA::draw_hline(x + 20, y + 14, 8, Color::WHITE);
            VGA::draw_vline(x + 24, y + 10, 8, Color::WHITE);
            break;
    }

    // 图标文字标签
    int tw = str_len(label) * 8;
    int tx = x + (48 - tw) / 2;
    if (hover) {
        VGA::draw_string(tx, y + 34, label, Color::WHITE);
    } else {
        VGA::draw_string(tx + 1, y + 35, label, Color::SHADOW);
        VGA::draw_string(tx, y + 34, label, Color::WHITE);
    }
}

// ===== 时钟 =====
void GUI::draw_clock() {
    int W = VGA::width();
    int H = VGA::height();
    int ty = H - 32;

    tick_counter++;
    int sec = (tick_counter / 30) % 60;
    int min = (tick_counter / 1800) % 60;
    int hr  = (tick_counter / 108000) % 24;
    if (hr == 0) hr = 12;
    if (hr > 12) hr -= 12;

    char time_str[9];
    time_str[0] = '0' + (hr / 10);
    time_str[1] = '0' + (hr % 10);
    time_str[2] = ':';
    time_str[3] = '0' + (min / 10);
    time_str[4] = '0' + (min % 10);
    time_str[5] = ':';
    time_str[6] = '0' + (sec / 10);
    time_str[7] = '0' + (sec % 10);
    time_str[8] = '\0';

    VGA::draw_string_bg(W - 72, ty + 11, time_str, Color::BLACK, Color::BTN_FACE);
}

// ===== 碰撞检测 =====
bool GUI::point_in_rect(int px, int py, int rx, int ry, int rw, int rh) {
    return (px >= rx && px < rx + rw && py >= ry && py < ry + rh);
}

// ===== 主更新 =====
void GUI::update() {
    int mx = Mouse::get_x();
    int my = Mouse::get_y();
    bool left = Mouse::left_button();
    bool clicked = (left && !last_left_btn);

    // 键盘处理
    if (Keyboard::has_key()) {
        char c = Keyboard::get_char();
        if (c == '\b') {
            if (text_len > 0) {
                text_len--;
                text_buf[text_len] = '\0';
            }
        } else if (c == '\n') {
            text_len = 0;
            text_buf[0] = '\0';
        } else if (c >= ' ' && c <= '~' && text_len < 48) {
            text_buf[text_len] = c;
            text_len++;
            text_buf[text_len] = '\0';
        }
        need_redraw = true;
    }

    // 鼠标移动
    if (mx != last_mx || my != last_my) {
        last_mx = mx;
        last_my = my;
        need_redraw = true;
    }

    // 鼠标点击
    if (clicked) {
        int H = VGA::height();
        int W = VGA::width();
        int ty = H - 32;

        // 开始按钮
        if (point_in_rect(mx, my, 3, ty + 3, 60, 26)) {
            start_menu_open = !start_menu_open;
            need_redraw = true;
        }
        // 点击菜单外部关闭
        else if (start_menu_open) {
            int menu_x = 3;
            int menu_y = H - 32 - 180;
            if (!point_in_rect(mx, my, menu_x, menu_y, 200, 180)) {
                start_menu_open = false;
                need_redraw = true;
            }
        }

        // 桌面图标：Files
        if (point_in_rect(mx, my, 13, 68, 52, 56)) {
            files_app_open = !files_app_open;
            if (files_app_open) fs_open_root();
            need_redraw = true;
        }

        // Files 应用点击处理
        if (files_app_open) {
            int app_x = 80;
            int app_y = 40;
            int panel_x = app_x + 16;
            int panel_y = app_y + 34;
            int panel_w = 220;
            int list_x = panel_x + 8;
            int list_y = panel_y + 56;

            if (current_depth > 1 && point_in_rect(mx, my, panel_x + 8, panel_y + 28, 80, 18)) {
                fs_go_back();
                need_redraw = true;
            }

            if (point_in_rect(mx, my, list_x - 4, list_y - 2, panel_w - 16, 20 * dir_entry_count)) {
                int selected = (my - (list_y - 2)) / 20;
                if (selected >= 0 && selected < dir_entry_count) {
                    selected_index = selected;
                    const FS::Entry* entry = dir_entries[selected_index];
                    if (entry->is_directory) {
                        fs_change_directory(entry);
                    } else {
                        opened_file = entry;
                    }
                    need_redraw = true;
                }
            }
        }

        // 开始菜单项点击
        if (start_menu_open) {
            int menu_x = 3;
            int menu_y = H - 32 - 180;

            // Shutdown（第6项，index=5，跳过分隔线index=4）
            int shutdown_y = menu_y + 8 + 5 * 26;
            if (point_in_rect(mx, my, menu_x + 28, shutdown_y, 168, 24)) {
                VGA::clear(Color::BLACK);

                // 关机画面
                int cx = W / 2;
                int cy = H / 2;
                VGA::fill_rect(cx - 120, cy - 40, 240, 80, Color::DARK_BLUE);
                VGA::draw_rect(cx - 120, cy - 40, 240, 80, Color::ACCENT);
                VGA::draw_string(cx - 80, cy - 15, "Shutting down...", Color::WHITE);
                VGA::draw_string(cx - 56, cy + 5, "Goodbye!", Color::LIGHT_GRAY);

                // 进度条背景
                VGA::fill_rect(cx - 80, cy + 22, 160, 8, Color::BORDER_DARK);
                VGA::draw_rect(cx - 80, cy + 22, 160, 8, Color::BTN_SHADOW);

                VGA::swap_buffers();

                // 模拟进度条
                for (int i = 0; i < 160; i++) {
                    VGA::fill_rect(cx - 80, cy + 22, i, 8, Color::ACCENT);
                    VGA::swap_buffers();
                    for (volatile int d = 0; d < 500000; d++) {}
                }

                // 最终黑屏
                VGA::clear(Color::BLACK);
                VGA::draw_string(cx - 96, cy, "It is now safe to", Color::LIGHT_GRAY);
                VGA::draw_string(cx - 104, cy + 14, "turn off your computer.", Color::LIGHT_GRAY);
                VGA::swap_buffers();

                while (1) asm volatile("hlt");
            }

            // About（第4项，index=3）
            int about_y = menu_y + 8 + 3 * 26;
            if (point_in_rect(mx, my, menu_x + 28, about_y, 168, 24)) {
                start_menu_open = false;
                // 显示 About 对话框（下一帧绘制）
                need_redraw = true;
            }
        }

        // 窗口内 Clear 按钮
        int win_w = 420, win_h = 300;
        int win_x = (W - win_w) / 2;
        int win_y = (H - 32 - win_h) / 2;
        int cx_base = win_x + 8;
        // 计算 Clear 按钮位置（和 draw_desktop 中一致）
        int btn_cy = win_y + 28 + 16 + 12 + 24 + 70 + 10 + 14 + 18 + 26;
        int btn_x = cx_base + win_w - 16 - 136 + 70;
        if (point_in_rect(mx, my, btn_x, btn_cy, 64, 22)) {
            text_len = 0;
            text_buf[0] = '\0';
            need_redraw = true;
        }
    }

    last_left_btn = left;

    // 时钟持续更新
    need_redraw = true;

    if (need_redraw) {
        draw_desktop();
        VGA::swap_buffers();
        need_redraw = false;
    }
}

void GUI::run() {
    while (1) {
        update();
        asm volatile("hlt");
    }
}