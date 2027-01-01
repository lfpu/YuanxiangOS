#include <yuanxiangos/shell_editor.h>
#include <cassert>
#include <cstring>
#include <cstdio>

using YuanxiangOS::Shell::Editor;

static void type(Editor& editor, const char* text) {
    while (*text) assert(editor.insert(*text++));
}

int main() {
    Editor editor;
    assert(editor.size() == 0);
    assert(!editor.backspace());
    assert(!editor.left());
    assert(!editor.right());
    type(editor, "helo");
    assert(editor.left());
    assert(editor.insert('l'));
    assert(std::strcmp(editor.text(), "hello") == 0);
    assert(editor.backspace());
    assert(std::strcmp(editor.text(), "helo") == 0);
    editor.home();
    assert(editor.cursor() == 0);
    editor.end();
    assert(editor.cursor() == editor.size());
    editor.clear();
    type(editor, "version");
    editor.remember();
    editor.clear();
    type(editor, "netstat");
    editor.remember();
    editor.clear();
    type(editor, "draft");
    assert(editor.older());
    assert(std::strcmp(editor.text(), "netstat") == 0);
    assert(editor.older());
    assert(std::strcmp(editor.text(), "version") == 0);
    assert(!editor.older());
    assert(editor.newer());
    assert(editor.newer());
    assert(std::strcmp(editor.text(), "draft") == 0);
    assert(!editor.newer());
    editor.clear();
    const char* commands[] = {"help", "version", "netstat", "uptime", "clear", "exit"};
    type(editor, "ver");
    assert(editor.complete(commands, 6));
    assert(std::strcmp(editor.text(), "version") == 0);
    editor.clear();
    for (unsigned i = 0; i < Editor::Capacity; ++i) assert(editor.insert('x'));
    assert(!editor.insert('y'));
    assert(editor.size() == Editor::Capacity);
    assert(editor.text()[Editor::Capacity] == 0);
    assert(!editor.insert('\n'));
    editor.clear();
    assert(!editor.insert('\x1b'));
    for (unsigned i = 0; i < 24; ++i) {
        editor.clear();
        assert(editor.insert(static_cast<char>('a' + i)));
        editor.remember();
    }
    editor.clear();
    for (unsigned i = 0; i < Editor::HistoryCapacity; ++i) assert(editor.older());
    assert(!editor.older());
    assert(std::strcmp(editor.text(), "i") == 0);
    std::puts("[PASS] Shell editor insertion, deletion, cursor movement, history, completion and capacity");
    return 0;
}
