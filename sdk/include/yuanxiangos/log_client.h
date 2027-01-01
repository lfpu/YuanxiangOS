#ifndef YUANXIANGOS_LOG_CLIENT_H
#define YUANXIANGOS_LOG_CLIENT_H
#include "log_query.h"

#if defined(__x86_64__)
namespace YuanxiangOS::Management {
namespace L = UserABI::Log;

class LogClient {
public:
    using Output = void (*)(void*, const char*);
    static const char* level_name(uint32_t n) {
        const char* names[] = {"ALL", "DEBUG", "INFO", "WARN", "ERROR"};
        return n < 5 ? names[n] : "UNKNOWN";
    }
    static const char* source_name(uint32_t n) {
        const char* names[] = {"ALL", "runtime", "network", "storage", "ssh", "http", "logging", "identity", "watchdog", "application", "audit"};
        return n <= 10 ? names[n] : "unknown";
    }
    static const char* event_name(uint32_t n) {
        const char* names[] = {"Unknown event", "Runtime ready", "Storage attached", "Network ready", "Network unavailable", "Service state changed", "Service request", "Application started", "Application stopped", "Authorization granted", "Authorization rejected", "Serial sink failed", "Serial sink recovered", "Persistence failed", "Service registry ready"};
        return n <= 14 ? names[n] : names[0];
    }
    static void format(const L::Record& r, char (&text)[192]) {
        unsigned p = 0;
        append(text, p, "#"); number(text, p, r.sequence);
        append(text, p, " ["); number(text, p, r.monotonic_ms);
        append(text, p, "ms] "); append(text, p, level_name(r.level));
        append(text, p, " "); append(text, p, source_name(r.source));
        append(text, p, ": "); append(text, p, event_name(r.event));
        append(text, p, " id="); number(text, p, r.subject);
        append(text, p, " result=");
        if (r.result < 0) append(text, p, "-");
        number(text, p, r.result < 0 ? static_cast<uint64_t>(-static_cast<int64_t>(r.result)) : static_cast<uint64_t>(r.result));
        append(text, p, " detail="); number(text, p, r.detail);
        text[p] = 0;
    }
    static bool recognizes(const char* text) {
        if (!text) return false;
        while (*text == ' ') ++text;
        const char name[] = "logs";
        for (unsigned i = 0; name[i]; ++i, ++text)
            if (*text != name[i]) return false;
        return !*text || *text == ' ';
    }
    static int32_t read(uint64_t after, uint32_t source, uint32_t level, L::Page& page) {
        page = {};
        const L::Request request{L::InterfaceVersion, L::PageCapacity, after, source, level};
        const int32_t result = L::query(request, page);
        if (result) return result;
        if (page.version != L::InterfaceVersion || page.count > L::PageCapacity ||
            page.next_sequence < after || page.next_sequence > page.newest_sequence ||
            (page.more && page.next_sequence == after)) return UserABI::InvalidArgument;
        return 0;
    }
    static uint32_t execute(const char* text, Output output, void* context) {
        if (!output || !recognizes(text)) return 1;
        while (*text == ' ') ++text;
        text += 4;
        while (*text == ' ') ++text;
        uint32_t source = 0, level = 0;
        while (*text) {
            char token[24]{};
            unsigned n = 0;
            while (*text && *text != ' ') {
                if (n >= sizeof(token) - 1) return usage(output, context);
                token[n++] = *text++;
            }
            while (*text == ' ') ++text;
            bool matched = false;
            for (uint32_t i = 1; i <= 10; ++i) {
                if (!source && equal(token, source_name(i))) { source = i; matched = true; break; }
            }
            if (!matched) {
                for (uint32_t i = 1; i <= 4; ++i) {
                    if (!level && equal(token, level_name(i))) { level = i; matched = true; break; }
                }
            }
            if (!matched) return usage(output, context);
        }
        uint64_t cursor = 0, ceiling = 0;
        bool found = false;
        for (unsigned batch = 0; batch < L::Capacity / L::PageCapacity + 1; ++batch) {
            L::Page page{};
            const int32_t result = read(cursor, source, level, page);
            if (result) {
                output(context, result == UserABI::PermissionDenied ? "Log access denied.\n" : "Log query unavailable.\n");
                return 1;
            }
            if (!batch) ceiling = page.newest_sequence;
            if (page.gap) output(context, "[Older log records overwritten]\n");
            for (uint32_t i = 0; i < page.count; ++i) {
                if (page.records[i].sequence > ceiling) break;
                char row[192]; format(page.records[i], row);
                output(context, row); output(context, "\n"); found = true;
            }
            cursor = page.next_sequence;
            if (!page.more || cursor >= ceiling) {
                if (!found) output(context, "No matching log records.\n");
                return 0;
            }
        }
        output(context, "[Log query batch limit reached]\n");
        return 0;
    }
private:
    static bool equal(const char* a, const char* b) {
        while (*a && *b) {
            char x = *a++, y = *b++;
            if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
            if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
            if (x != y) return false;
        }
        return !*a && !*b;
    }
    static uint32_t usage(Output output, void* context) {
        output(context, "Usage: logs [source] [debug|info|warn|error]\nSources: runtime network storage ssh http logging identity watchdog application audit\n");
        return 1;
    }
    static void append(char (&text)[192], unsigned& p, const char* value) {
        while (*value && p < 191) text[p++] = *value++;
    }
    static void number(char (&text)[192], unsigned& p, uint64_t value) {
        char digits[20]; unsigned n = 0;
        do { digits[n++] = static_cast<char>('0' + value % 10u); value /= 10u; } while (value);
        while (n && p < 191) text[p++] = digits[--n];
    }
};
}
#endif
#endif
