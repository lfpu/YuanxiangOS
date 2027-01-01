#include <cassert>
#include <cstdio>
#include <cstring>
#include <climits>
#include "../../apps/terminal/scrollback.h"

using namespace YuanxiangOSTerminal;

int main() {
    Scrollback<4, 8> history;
    assert(history.count() == 1 && history.offset() == 0);
    history.append("one\ntwo\nthree\nfour");
    assert(history.count() == 4);
    assert(history.first(2) == 2);
    assert(history.scroll(1, 2));
    assert(history.first(2) == 1);
    assert(std::strcmp(history.row(history.first(2)), "two") == 0);
    history.append("\nfive");
    history.clamp(2);
    assert(std::strcmp(history.row(history.first(2)), "two") == 0);
    assert(history.scroll(INT_MIN, 2));
    assert(history.offset() == 0 && history.first(2) == 2);
    assert(history.scroll(INT_MAX, 2));
    assert(history.offset() == 2 && history.first(2) == 0);
    history.follow();
    assert(history.offset() == 0);
    std::puts("[PASS] Ring capacity, chronological ordering, anchor, follow and saturated scrolling");

    history.clear();
    history.append("abcdefghijk");
    assert(history.count() == 2);
    assert(std::strcmp(history.row(0), "abcdefgh") == 0);
    assert(std::strcmp(history.row(1), "ijk") == 0);
    history.set_width(3, 2);
    assert(history.wrapped_count(3) == 4);
    assert(history.first(2) == 2);
    char row[9] = {};
    const char* expected[] = {"abc", "def", "ghi", "jk"};
    for (unsigned i = 0; i < 4; ++i) {
        history.wrapped_row(i, 3, row);
        assert(std::strcmp(row, expected[i]) == 0);
    }
    assert(history.scroll(2, 2));
    assert(history.first(2) == 0);
    history.set_width(8, 2);
    assert(history.offset() == 0);
    history.clear();
    assert(history.count() == 1 && history.offset() == 0);
    history.append("\r\tX\n");
    assert(std::strcmp(history.row(0), "?X") == 0);
    assert(std::strcmp(history.row(1), "") == 0);
    std::puts("[PASS] Long rows, narrow viewport wrapping, resize and clear");

    // Storage boundaries must never become visual newline boundaries.
    Scrollback<1024, 60> wide;
    char longLine[241];
    for (unsigned i = 0; i < 240; ++i) longLine[i] = static_cast<char>('A' + i % 26);
    longLine[240] = 0;
    wide.append(longLine);
    assert(wide.count() == 4);
    char display[505]{};
    const unsigned widths[] = {1, 35, 59, 60, 61, 63, 64, 90, 155, 235, 240, 504};
    for (unsigned width : widths) {
        wide.set_width(width, 20);
        assert(wide.wrapped_count(width) == (240 + width - 1) / width);
        unsigned consumed = 0;
        for (unsigned i = 0; i < wide.wrapped_count(width); ++i) {
            wide.wrapped_row(i, width, display);
            for (unsigned j = 0; display[j]; ++j) {
                assert(consumed < 240);
                assert(display[j] == longLine[consumed++]);
            }
        }
        assert(consumed == 240);
    }
    wide.append("\nsecond\n\nlast");
    assert(wide.wrapped_count(504) == 4);
    wide.wrapped_row(0, 504, display);
    assert(std::strcmp(display, longLine) == 0);
    wide.wrapped_row(1, 504, display);
    assert(std::strcmp(display, "second") == 0);
    wide.wrapped_row(2, 504, display);
    assert(std::strcmp(display, "") == 0);
    wide.wrapped_row(3, 504, display);
    assert(std::strcmp(display, "last") == 0);
    wide.clear();
    wide.append("123456789012345678901234567890123456789012345678901234567890");
    wide.append("abcdef");
    assert(wide.wrapped_count(90) == 1);
    wide.wrapped_row(0, 90, display);
    assert(std::strlen(display) == 66);
    assert(std::strcmp(display + 60, "abcdef") == 0);
    wide.set_width(35, 1);
    assert(wide.wrapped_count(35) == 2);
    wide.set_width(155, 20);
    assert(wide.wrapped_count(155) == 1);
    std::puts("[PASS] Dynamic viewport widths, continuous long lines, exact chunk boundaries and explicit newlines");

    Scrollback<4, 8> overflow;
    overflow.append("abcdefghijklmnopqrstuvwxyz0123456789");
    assert(overflow.count() == 4);
    assert(overflow.wrapped_count(64) == 1);
    overflow.wrapped_row(0, 64, display);
    assert(std::strcmp(display, "ijklmnopqrstuvwxyz0123456789") == 0);
    overflow.append("\nEND");
    assert(overflow.wrapped_count(64) == 2);
    overflow.wrapped_row(1, 64, display);
    assert(std::strcmp(display, "END") == 0);
    std::puts("[PASS] Bounded ring eviction preserves retained logical-line suffix and explicit line breaks");

    const auto bottom = scrollbar(760, 420, 1024, 20, 0);
    const auto top = scrollbar(760, 420, 1024, 20, 1004);
    assert(bottom.maximum == 1004);
    assert(bottom.thumb_y + bottom.thumb_height == bottom.y + bottom.height);
    assert(top.thumb_y == top.y);
    assert(bottom.offset_at(bottom.y, 0) == 1004);
    assert(bottom.offset_at(bottom.y + bottom.height, 0) == 0);
    assert(scrollbar(760, 420, 10, 20, 0).maximum == 0);
    assert(scrollbar(760, 40, 100, 20, 0).maximum == 0);
    std::puts("[PASS] Scrollbar geometry and bounds");

    static_assert(CellWidth == 8, "SDK text advance mismatch");
    static_assert(MaxVisibleRows + 5 <= 64, "Draw command budget exceeded");
    assert(Padding + 40 * CellWidth == 330);
    std::puts("[PASS] Fixed character advance and bounded frame command budget");
    return 0;
}
