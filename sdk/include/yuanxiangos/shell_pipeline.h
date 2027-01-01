#ifndef YUANXIANGOS_SHELL_PIPELINE_H
#define YUANXIANGOS_SHELL_PIPELINE_H

#include "shell_arguments.h"

namespace YuanxiangOS::Shell {

constexpr uint32_t PipelineCapacity = 3;

enum class PipelineResult : uint8_t {
    Ok, InvalidSyntax, TooLong, TooManyStages, InvalidArguments, UnsupportedOperator
};

// Parsing never launches a process or modifies a file.
struct Pipeline {
    Arguments stages[PipelineCapacity]{};
    Arguments input_path{};
    Arguments output_path{};
    uint32_t count = 0;
    bool background = false;
    bool append = false;

    PipelineResult parse(const char* line) {
        *this = {};
        if (!line) return PipelineResult::InvalidSyntax;
        uint32_t length = 0;
        while (length <= CommandLineCapacity && line[length]) ++length;
        if (length > CommandLineCapacity) return PipelineResult::TooLong;
        Pipeline candidate{};
        char segment[CommandLineCapacity + 1]{};
        uint32_t used = 0;
        char quote = 0;
        enum class Target { Command, Input, Output };
        Target target = Target::Command;
        auto flush = [&]() -> bool {
            segment[used] = 0;
            Arguments parsed{};
            if (parsed.parse(segment) != ParseResult::Ok || !parsed.count || !parsed.at(0)[0]) return false;
            if (target == Target::Command) {
                if (candidate.count >= PipelineCapacity) return false;
                candidate.stages[candidate.count++] = parsed;
            } else {
                if (parsed.count != 1) return false;
                auto& path = target == Target::Input ? candidate.input_path : candidate.output_path;
                if (path.count) return false;
                path = parsed;
            }
            used = 0;
            return true;
        };
        for (uint32_t i = 0; i < length; ++i) {
            const char ch = line[i];
            if (static_cast<unsigned char>(ch) < 32 || static_cast<unsigned char>(ch) > 126)
                return PipelineResult::InvalidSyntax;
            if (ch == '\\' && quote != '\'') {
                if (i + 1 == length) return PipelineResult::InvalidSyntax;
                segment[used++] = ch;
                segment[used++] = line[++i];
                continue;
            }
            if (ch == '\'' || ch == '"') {
                if (!quote) quote = ch;
                else if (quote == ch) quote = 0;
                segment[used++] = ch;
                continue;
            }
            if (quote || (ch != '|' && ch != '<' && ch != '>' && ch != '&')) {
                segment[used++] = ch;
                continue;
            }
            if (!flush()) return PipelineResult::InvalidArguments;
            if (ch == '|') {
                if (candidate.output_path.count) return PipelineResult::InvalidSyntax;
                if (candidate.count >= PipelineCapacity) return PipelineResult::TooManyStages;
                target = Target::Command;
            } else if (ch == '<') {
                if (candidate.count != 1 || candidate.input_path.count) return PipelineResult::InvalidSyntax;
                target = Target::Input;
            } else if (ch == '>') {
                if (candidate.output_path.count) return PipelineResult::InvalidSyntax;
                candidate.append = i + 1 < length && line[i + 1] == '>';
                if (candidate.append) ++i;
                target = Target::Output;
            } else {
                for (++i; i < length; ++i)
                    if (line[i] != ' ') return PipelineResult::UnsupportedOperator;
                candidate.background = true;
                *this = candidate;
                return PipelineResult::Ok;
            }
        }
        if (quote || !flush()) return PipelineResult::InvalidSyntax;
        *this = candidate;
        return PipelineResult::Ok;
    }
};

}
#endif
