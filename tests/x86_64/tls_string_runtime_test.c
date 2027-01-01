#include <assert.h>
#include <stddef.h>
/* Declare the tested functions directly: do not import glibc fortified
 * wrappers, which may replace the YuanxiangOS implementations under test.
 * The test build renames these symbols using compiler definitions. */
int memcmp(const void* left, const void* right, size_t count);
size_t strlen(const char* text);
int strcmp(const char* left, const char* right);
int strncmp(const char* left, const char* right, size_t count);
char* strncpy(char* dest, const char* src, size_t count);
char* strstr(const char* haystack, const char* needle);
#include <stdio.h>

int yuanxiangos_tls_tolower(int value);
int yuanxiangos_tls_toupper(int value);
int yuanxiangos_tls_isalnum(int value);
int yuanxiangos_tls_isascii(int value);
int yuanxiangos_tls_isspace(int value);

int main(void) {
    const char high[] = {(char)255, 0};
    const char low[] = {1, 0};
    assert(strcmp(high, low) > 0);
    assert(strcmp("abc", "abc") == 0);
    assert(strcmp("abc", "abcd") < 0);
    assert(strncmp(high, low, 1) > 0);
    assert(strncmp("a", "b", 0) == 0);
    assert(strncmp("abcX", "abcY", 3) == 0);
    assert(strncmp("a", "ab", 2) < 0);
    assert(memcmp(high, low, 1) > 0);
    assert(memcmp(high, low, 0) == 0);
    assert(strlen("") == 0);
    assert(strlen("abc") == 3);

    char dest[6] = {'X','X','X','X','X','Z'};
    assert(strncpy(dest, "ab", 5) == dest);
    assert(memcmp(dest, "ab\0\0\0", 5) == 0);
    assert(dest[5] == 'Z');
    assert(strncpy(dest, "abcdef", 3) == dest);
    assert(memcmp(dest, "abc", 3) == 0);
    assert(dest[3] == 0);
    assert(strncpy(dest, "q", 0) == dest);
    assert(dest[0] == 'a');

    const char text[] = "abababc";
    assert(strstr(text, "") == text);
    assert(strstr(text, "ababc") == text + 2);
    assert(strstr(text, "abc") == text + 4);
    assert(strstr(text, "abd") == NULL);
    assert(strstr(text, "abababcd") == NULL);
    assert(strstr("", "a") == NULL);

    for (int c = -1; c <= 256; ++c) {
        assert(yuanxiangos_tls_tolower(c) == ((c >= 'A' && c <= 'Z') ? c + 32 : c));
        assert(yuanxiangos_tls_toupper(c) == ((c >= 'a' && c <= 'z') ? c - 32 : c));
        assert(yuanxiangos_tls_isascii(c) == (c >= 0 && c <= 127));
        assert(yuanxiangos_tls_isalnum(c) == ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')));
        assert(yuanxiangos_tls_isspace(c) == (c == ' ' || (c >= 9 && c <= 13)));
    }
    puts("TLS string runtime: PASS");
    return 0;
}
