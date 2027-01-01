#include "../../kernel/process/startup_context.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace YuanxiangOS::Process;
using namespace YuanxiangOS::UserABI;
constexpr uint64_t Base = 0x70000000u;

static StartupContext context(const StartupImage& image) {
    StartupContext value{};
    std::memcpy(&value, image.data, sizeof(value));
    return value;
}

static uint64_t pointer_at(const StartupImage& image, uint64_t address) {
    assert(address >= Base && address - Base + 8 <= image.used);
    uint64_t value = 0;
    std::memcpy(&value, image.data + address - Base, sizeof(value));
    return value;
}

static const char* string_at(const StartupImage& image, uint64_t address) {
    assert(address >= Base && address - Base < image.used);
    const char* value = reinterpret_cast<const char*>(image.data + address - Base);
    assert(std::memchr(value, 0, image.used - (address - Base)));
    return value;
}

int main() {
    StartupImage image;
    char argument[] = "hello world";
    const char* argv[] = {"echo", argument, ""};
    const char* envp[] = {"PATH=/Applications", "EMPTY="};
    StartupRequest request{300, CliMode, 3, argv, 2, envp, "/Documents", 42, 11, 12, 13};
    assert(image.build(request, Base));
    auto value = context(image);
    assert(value.magic == StartupMagic && value.version == StartupVersion);
    assert(value.struct_size == sizeof(value) && value.total_bytes == image.used);
    assert(value.app_id == 300 && value.execution_mode == CliMode);
    assert(value.argc == 3 && value.envc == 2 && value.context_handle == 42);
    assert(value.stdin_handle == 11 && value.stdout_handle == 12 && value.stderr_handle == 13 && !value.reserved);
    argument[0] = 'X';
    assert(!std::strcmp(string_at(image, pointer_at(image, value.argv)), "echo"));
    assert(!std::strcmp(string_at(image, pointer_at(image, value.argv + 8)), "hello world"));
    assert(!std::strcmp(string_at(image, pointer_at(image, value.argv + 16)), ""));
    assert(!pointer_at(image, value.argv + 24));
    assert(!std::strcmp(string_at(image, pointer_at(image, value.envp)), "PATH=/Applications"));
    assert(!std::strcmp(string_at(image, pointer_at(image, value.envp + 8)), "EMPTY="));
    assert(!pointer_at(image, value.envp + 16));
    assert(!std::strcmp(string_at(image, value.cwd), "/Documents"));
    for (uint32_t i = image.used; i < sizeof(image.data); ++i) assert(!image.data[i]);
    std::puts("[PASS] Startup layout, private copies, context handles and null-terminated vectors");

    request.argc = 0;
    assert(!image.build(request, Base) && !image.used);
    request.argc = StartupMaxArguments + 1;
    assert(!image.build(request, Base) && !image.used);
    request.argc = 3;
    request.envc = StartupMaxEnvironment + 1;
    assert(!image.build(request, Base) && !image.used);
    request.envc = 2;
    assert(!image.build(request, Base + 1));
    assert(!image.build(request, UINT64_MAX - 15));
    request.mode = GuiMode | CliMode;
    assert(!image.build(request, Base));
    request.mode = CliMode;
    request.cwd = "relative";
    assert(!image.build(request, Base));
    request.cwd = "/";
    const char* invalid_env[] = {"=value", "NO_SEPARATOR"};
    request.envp = invalid_env;
    assert(!image.build(request, Base));
    std::puts("[PASS] Invalid counts, modes, paths, environment and address overflow rejected");

    char long_string[StartupStringCapacity];
    std::memset(long_string, 'a', sizeof(long_string));
    const char* many[StartupMaxArguments];
    for (auto& item : many) item = long_string;
    request.argv = many;
    request.argc = 1;
    request.envc = 0;
    request.envp = nullptr;
    assert(!image.build(request, Base) && !image.used);
    long_string[sizeof(long_string) - 1] = 0;
    assert(image.build(request, Base));
    request.argc = StartupMaxArguments;
    assert(!image.build(request, Base) && !image.used);
    for (auto& item : many) item = "a";
    assert(image.build(request, Base));
    value = context(image);
    assert(value.argc == StartupMaxArguments && !pointer_at(image, value.argv + 8 * value.argc));
    assert(!pointer_at(image, value.envp));
    std::puts("[PASS] String limits, aggregate capacity, maximum argc and empty environment");
    std::puts("[PASS] Startup context host acceptance 3/3");
}
