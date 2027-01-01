#include "../../sdk/include/yuanxiangos/shell_arguments.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::Shell;

int main() {
    Arguments args;
    assert(args.parse("  echo  hello world  ") == ParseResult::Ok);
    assert(args.count == 3 && !std::strcmp(args.at(0), "echo"));
    assert(!std::strcmp(args.at(1), "hello") && !std::strcmp(args.at(2), "world"));
    assert(!args.at(3));
    assert(args.parse("echo \"hello world\" '' a\\ b") == ParseResult::Ok);
    assert(args.count == 4 && !std::strcmp(args.at(1), "hello world"));
    assert(!std::strcmp(args.at(2), "") && !std::strcmp(args.at(3), "a b"));
    assert(args.parse("echo ab\"cd\"ef 'a|b' \\>") == ParseResult::Ok);
    assert(!std::strcmp(args.at(1), "abcdef") && !std::strcmp(args.at(2), "a|b"));
    assert(!std::strcmp(args.at(3), ">"));
    const Arguments copy = args;
    args = {};
    assert(!std::strcmp(copy.at(1), "abcdef"));
    std::puts("[PASS] Bounded argument parsing, quoting, escaping and relocatable storage");

    assert(args.parse("") == ParseResult::Empty);
    assert(args.parse("   ") == ParseResult::Empty);
    assert(args.parse("'' arg") == ParseResult::InvalidCharacter);
    assert(args.parse("echo 'unfinished") == ParseResult::UnclosedQuote);
    assert(args.parse("echo \\") == ParseResult::InvalidEscape);
    assert(args.parse("echo a | echo b") == ParseResult::UnsupportedOperator);
    assert(args.parse("echo a > file") == ParseResult::UnsupportedOperator);
    assert(args.parse("echo a &") == ParseResult::UnsupportedOperator);
    assert(args.parse("echo a; echo b") == ParseResult::UnsupportedOperator);
    assert(args.parse("echo\ninvalid") == ParseResult::InvalidCharacter);
    assert(!args.count && !args.at(0));
    std::puts("[PASS] Malformed input and unsupported shell operators rejected transactionally");

    char line[CommandLineCapacity + 2]{};
    std::memset(line, 'a', CommandLineCapacity);
    assert(args.parse(line) == ParseResult::Ok && args.count == 1);
    line[CommandLineCapacity] = 'a';
    assert(args.parse(line) == ParseResult::TooLong && !args.count);
    char many[80]{};
    for (uint32_t i = 0; i < ArgumentCapacity; ++i) {
        many[2 * i] = 'a';
        many[2 * i + 1] = ' ';
    }
    assert(args.parse(many) == ParseResult::Ok && args.count == ArgumentCapacity);
    many[2 * ArgumentCapacity] = 'b';
    assert(args.parse(many) == ParseResult::TooManyArguments && !args.count);
    std::puts("[PASS] Maximum line length and argument count boundaries");
    std::puts("[PASS] Shell argument parser host acceptance 3/3");
}
