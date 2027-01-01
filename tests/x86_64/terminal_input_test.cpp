#include "../../apps/ssh_service/terminal_input.h"
#include <cassert>
#include <cstring>
#include <cstdio>

using YuanxiangOS::SSH::TerminalInput;
using YuanxiangOS::SSH::TerminalAction;

int main() {
    TerminalInput input;
    assert(input.feed('h') == TerminalAction::Redraw);
    assert(input.feed('e') == TerminalAction::Redraw);
    assert(input.feed(9) == TerminalAction::Redraw);
    assert(std::strcmp(input.editor.text(), "help") == 0);
    assert(input.feed('\r') == TerminalAction::Submit);
    input.editor.remember();
    input.editor.clear();
    assert(input.feed('\n') == TerminalAction::None);
    input.feed(27);
    input.feed('[');
    assert(input.feed('A') == TerminalAction::Redraw);
    assert(std::strcmp(input.editor.text(), "help") == 0);
    input.feed(27);
    input.feed('[');
    assert(input.feed('D') == TerminalAction::Redraw);
    assert(input.editor.cursor() == 3);
    assert(input.feed(127) == TerminalAction::Redraw);
    assert(std::strcmp(input.editor.text(), "hep") == 0);
    assert(input.feed(3) == TerminalAction::Cancel);
    assert(input.editor.size() == 0);
    assert(input.feed(12) == TerminalAction::Clear);
    input.feed(27);
    input.feed('[');
    input.feed('3');
    input.feed('~');
    assert(input.editor.size() == 0);
    assert(input.feed(4) == TerminalAction::Exit);
    for (unsigned i = 0; i < 128; ++i) assert(input.feed('x') == TerminalAction::Redraw);
    assert(input.feed('y') == TerminalAction::None);
    assert(input.editor.size() == 128);
    std::puts("[PASS] SSH terminal input, history, completion, cursor, control keys and capacity");
    return 0;
}
