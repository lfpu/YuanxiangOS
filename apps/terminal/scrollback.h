#ifndef YUANXIANGOS_TERMINAL_SCROLLBACK_H
#define YUANXIANGOS_TERMINAL_SCROLLBACK_H

namespace YuanxiangOSTerminal {

// Bounded history, indexed chronologically from the oldest retained row.
// A nonzero offset anchors the historical viewport as new rows arrive.
template<unsigned Rows, unsigned Columns>
class Scrollback {
    static_assert(Rows > 1 && Columns > 0, "Invalid scrollback capacity");
    // Storage chunks are independent of the viewport width. A continuation
    // flag joins adjacent chunks belonging to the same logical output line.
    char lines_[Rows][Columns + 1] = {};
    bool continuation_[Rows] = {};
    unsigned lengths_[Rows] = {};
    unsigned current_ = 0, count_ = 1, column_ = 0;
    unsigned offset_ = 0, width_ = Columns;

    unsigned physical(unsigned index) const {
        return (current_ + Rows + 1 - count_ + index) % Rows;
    }
    bool joins(unsigned index) const {
        return index > 0 && index < count_ && continuation_[physical(index)];
    }
    unsigned group_length(unsigned& index) const {
        unsigned length = lengths_[physical(index++)];
        while (joins(index)) length += lengths_[physical(index++)];
        return length;
    }
    static unsigned span(unsigned length, unsigned width) {
        return length ? 1 + (length - 1) / width : 1;
    }
    void next_chunk(bool continuation) {
        current_ = (current_ + 1) % Rows;
        if (count_ < Rows) ++count_;
        continuation_[current_] = continuation;
        column_ = lengths_[current_] = 0;
        lines_[current_][0] = 0;
    }
public:
    unsigned count() const { return count_; }
    unsigned offset() const { return offset_; }
    unsigned max_offset(unsigned visible) const {
        const unsigned total = wrapped_count(width_);
        return total > visible ? total - visible : 0;
    }
    void set_width(unsigned width, unsigned visible) {
        if (!width) width = 1;
        if (width != width_) {
            if (offset_) {
                const unsigned oldTotal = wrapped_count(width_);
                const unsigned oldEnd = oldTotal - (offset_ < oldTotal ? offset_ : oldTotal);
                unsigned oldRows = 0, newRows = 0;
                for (unsigned i = 0; i < count_;) {
                    const unsigned length = group_length(i);
                    const unsigned oldSpan = span(length, width_);
                    const unsigned newSpan = span(length, width);
                    if (oldRows + oldSpan >= oldEnd) {
                        unsigned chars = (oldEnd - oldRows) * width_;
                        if (chars > length) chars = length;
                        const unsigned part = chars ? span(chars, width) : (oldEnd > oldRows ? 1 : 0);
                        newRows += part < newSpan ? part : newSpan;
                        break;
                    }
                    oldRows += oldSpan;
                    newRows += newSpan;
                }
                const unsigned total = wrapped_count(width);
                offset_ = total > newRows ? total - newRows : 0;
            }
            width_ = width;
        }
        clamp(visible);
    }
    void clamp(unsigned visible) {
        const unsigned limit = max_offset(visible);
        if (offset_ > limit) offset_ = limit;
    }
    void set_offset(unsigned offset, unsigned visible) { offset_ = offset; clamp(visible); }
    bool scroll(int delta, unsigned visible) {
        const unsigned before = offset_;
        clamp(visible);
        if (delta > 0) {
            const unsigned room = max_offset(visible) - offset_;
            const unsigned amount = static_cast<unsigned>(delta);
            offset_ += amount < room ? amount : room;
        } else if (delta < 0) {
            const unsigned amount = 0u - static_cast<unsigned>(delta);
            offset_ -= amount < offset_ ? amount : offset_;
        }
        return before != offset_;
    }
    void follow() { offset_ = 0; }
    void clear() {
        current_ = column_ = offset_ = 0;
        count_ = 1;
        lengths_[0] = 0;
        continuation_[0] = false;
        lines_[0][0] = 0;
    }
    void newline() {
        next_chunk(false);
        if (offset_) ++offset_;
    }
    void append(const char* text) {
        if (!text) return;
        unsigned logicalLength = column_;
        if (offset_) {
            unsigned index = count_ - 1;
            while (joins(index)) logicalLength += lengths_[physical(--index)];
        }
        while (*text) {
            char c = *text++;
            if (c == '\r') continue;
            if (c == '\n') { newline(); logicalLength = 0; continue; }
            if (c < 32 || c > 126) c = '?';
            if (offset_ && logicalLength && logicalLength % width_ == 0) ++offset_;
            if (column_ == Columns) {
                const bool evicts = count_ == Rows;
                const bool sameLine = evicts && joins(1);
                // If an exceptionally long line consumes the complete ring,
                // its oldest chunk is evicted; the retained suffix stays valid.
                if (sameLine && logicalLength == Rows * Columns) logicalLength -= Columns;
                next_chunk(true);
            }
            lines_[current_][column_++] = c;
            lines_[current_][column_] = 0;
            lengths_[current_] = column_;
            ++logicalLength;
        }
    }
    const char* row(unsigned index) const {
        return index < count_ ? lines_[physical(index)] : "";
    }
    unsigned wrapped_count(unsigned width) const {
        if (!width) width = 1;
        unsigned total = 0;
        for (unsigned i = 0; i < count_;) total += span(group_length(i), width);
        return total;
    }
    // Caller supplies at least width + 1 bytes. The viewport can be wider
    // than an individual storage chunk without introducing false newlines.
    void wrapped_row(unsigned index, unsigned width, char* out) const {
        if (!width) width = 1;
        out[0] = 0;
        for (unsigned i = 0; i < count_;) {
            const unsigned first = i;
            const unsigned length = group_length(i);
            const unsigned rows = span(length, width);
            if (index >= rows) { index -= rows; continue; }
            unsigned skip = index * width, n = 0;
            for (unsigned chunk = first; chunk < i && n < width; ++chunk) {
                const unsigned slot = physical(chunk);
                const unsigned size = lengths_[slot];
                if (skip >= size) { skip -= size; continue; }
                for (unsigned j = skip; j < size && n < width; ++j)
                    out[n++] = lines_[slot][j];
                skip = 0;
            }
            out[n] = 0;
            return;
        }
    }
    unsigned first(unsigned visible) const {
        const unsigned limit = max_offset(visible);
        return limit - (offset_ < limit ? offset_ : limit);
    }
};

constexpr int CellWidth = 8;
constexpr int RowHeight = 18;
constexpr int Padding = 10;
constexpr unsigned MaxVisibleRows = 56;

struct Scrollbar {
    int x, y, width, height, thumb_y, thumb_height;
    unsigned maximum;
    unsigned offset_at(int pointer_y, int grab) const {
        const int travel = height - thumb_height;
        if (travel <= 0 || !maximum) return 0;
        int pos = pointer_y - y - grab;
        if (pos < 0) pos = 0;
        if (pos > travel) pos = travel;
        return maximum - static_cast<unsigned>((static_cast<unsigned long long>(pos) * maximum + travel / 2) / travel);
    }
};

inline Scrollbar scrollbar(int width, int height, unsigned total, unsigned visible, unsigned offset) {
    Scrollbar bar = {width - 16, Padding, 8, height - 40, Padding, 0, 0};
    if (bar.height <= 0 || !visible || total <= visible) return bar;
    bar.maximum = total - visible;
    if (offset > bar.maximum) offset = bar.maximum;
    bar.thumb_height = static_cast<int>(static_cast<unsigned long long>(bar.height) * visible / total);
    if (bar.thumb_height < 16) bar.thumb_height = 16;
    if (bar.thumb_height > bar.height) bar.thumb_height = bar.height;
    const int travel = bar.height - bar.thumb_height;
    bar.thumb_y += static_cast<int>(static_cast<unsigned long long>(travel) * (bar.maximum - offset) / bar.maximum);
    return bar;
}

} // namespace YuanxiangOSTerminal
#endif
