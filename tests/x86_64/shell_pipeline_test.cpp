#include "../../sdk/include/yuanxiangos/shell_pipeline.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using namespace YuanxiangOS::Shell;

int main() {
    Pipeline plan{};
    assert(plan.parse("echo hello") == PipelineResult::Ok);
    assert(plan.count == 1 && !plan.background);
    assert(plan.parse("echo hello | filter | sink &") == PipelineResult::Ok);
    assert(plan.count == 3 && plan.background);
    assert(!std::strcmp(plan.stages[1].at(0), "filter"));
    assert(plan.parse("echo 'a|b&c>d' | sink") == PipelineResult::Ok);
    assert(plan.count == 2);
    assert(!std::strcmp(plan.stages[0].at(1), "a|b&c>d"));
    std::puts("[PASS] Compound syntax and quoted operator preservation");
    assert(plan.parse("source < /README.TXT | sink >> '/tmp/out file'") == PipelineResult::Ok);
    assert(plan.count == 2 && plan.append);
    assert(!std::strcmp(plan.input_path.at(0), "/README.TXT"));
    assert(!std::strcmp(plan.output_path.at(0), "/tmp/out file"));
    assert(plan.parse("echo x > /tmp/result &") == PipelineResult::Ok);
    assert(plan.background && !plan.append);
    std::puts("[PASS] Input, output, append and background parsing");
    const char* invalid[] = {"", "| echo", "echo |", "echo || sink", "echo && sink", "echo & sink", "echo >", "echo >>> out", "echo > out | sink", "echo < a < b", "echo | sink < a", "echo > a > b", "echo > a b", "echo 'unterminated", "a|b|c|d", "echo ; sink"};
    for (const auto* line : invalid) {
        assert(plan.parse(line) != PipelineResult::Ok);
        assert(!plan.count && !plan.input_path.count && !plan.output_path.count && !plan.background);
    }
    std::puts("[PASS] Malformed syntax, unsupported operators and atomic rejection");
    char large[CommandLineCapacity + 2]{};
    std::memset(large, 'x', CommandLineCapacity);
    assert(plan.parse(large) == PipelineResult::Ok);
    large[CommandLineCapacity] = 'x';
    assert(plan.parse(large) == PipelineResult::TooLong && !plan.count);
    std::puts("[PASS] Bounded command storage and stage capacity");
    std::puts("[PASS] Shell pipeline parser acceptance 4/4");
}
