#include <yuanxiangos/shell_path.h>
#include <cassert>
#include <cstring>
#include <cstdio>

using YuanxiangOS::Shell::normalize_path;

int main() {
    char path[128] = {};
    assert(normalize_path("/", "Documents", path));
    assert(std::strcmp(path, "/Documents") == 0);
    assert(normalize_path("/Documents", "../Applications", path));
    assert(std::strcmp(path, "/Applications") == 0);
    assert(normalize_path("/Documents", "/", path));
    assert(std::strcmp(path, "/") == 0);
    assert(normalize_path("/Documents", "../../..", path));
    assert(std::strcmp(path, "/") == 0);
    assert(normalize_path("/Documents", "./notes//file.txt", path));
    assert(std::strcmp(path, "/Documents/notes/file.txt") == 0);
    assert(normalize_path("/Documents", "", path));
    assert(std::strcmp(path, "/Documents") == 0);
    assert(!normalize_path("/", "abcdefghijklmnopqrstuvwxyz123456", path));
    assert(!normalize_path("/", "invalid\npath", path));
    assert(!normalize_path("relative", "file.txt", path));
    assert(!normalize_path("/", "/abcdefghijklmnopqrstuvwxyz12345/abcdefghijklmnopqrstuvwxyz12345/abcdefghijklmnopqrstuvwxyz12345/abcdefghijklmnopqrstuvwxyz12345", path));
    std::puts("[PASS] Shell path normalization and boundary checks");
    return 0;
}
