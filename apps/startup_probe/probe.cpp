#include <yuanxiangos/user_manifest.h>
#include <yuanxiangos/startup.h>
#include <yuanxiangos/syscall.h>

using namespace YuanxiangOS::UserABI;

YUANXIANGOS_USER_MANIFEST static const Manifest manifest = {
    ManifestMagic, ManifestVersion, sizeof(Manifest), Version,
    300, 0, 0, 0, 0, 0, "Startup Probe", "",
    ApplicationType::Cli, CliMode, LaunchPolicy::MultipleInstances,
    2, 0, 0, "startup-probe", {}
};

static bool inside(const StartupContext* context, uint64_t address, uint32_t bytes) {
    const uint64_t base = reinterpret_cast<uintptr_t>(context);
    return address >= base && address - base <= context->total_bytes &&
           bytes <= context->total_bytes - (address - base);
}

static bool equal(const StartupContext* context, uint64_t address, const char* expected) {
    for (uint32_t i = 0; i < StartupStringCapacity; ++i) {
        if (address > UINT64_MAX - i || !inside(context, address + i, 1)) return false;
        const char value = *reinterpret_cast<const char*>(address + i);
        if (value != expected[i]) return false;
        if (!value) return true;
    }
    return false;
}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start(const StartupContext* context) {
    uint16_t cs;
    asm volatile("movw %%cs, %0" : "=r"(cs));
    if ((cs & 3u) != 3u || !pid() || abi_version() != Version) exit(1);
    if (!context || context->magic != StartupMagic || context->version != StartupVersion ||
        context->struct_size != sizeof(StartupContext) || context->total_bytes < sizeof(StartupContext) ||
        context->total_bytes > StartupMaxBytes) exit(2);
    if (context->app_id != 300 || context->execution_mode != CliMode ||
        context->argc != 3 || context->envc != 2 || context->reserved) exit(3);
    if (!inside(context, context->argv, 4 * sizeof(uint64_t)) ||
        !inside(context, context->envp, 3 * sizeof(uint64_t)) ||
        (context->argv & 7u) || (context->envp & 7u)) exit(4);
    const auto* argv = reinterpret_cast<const uint64_t*>(context->argv);
    const auto* envp = reinterpret_cast<const uint64_t*>(context->envp);
    if (argv[3] || envp[2]) exit(5);
    if (!equal(context, argv[0], "startup-probe") ||
        !equal(context, argv[1], "hello world") || !equal(context, argv[2], "")) exit(6);
    if (!equal(context, envp[0], "PATH=/Applications") ||
        !equal(context, envp[1], "EMPTY=") || !equal(context, context->cwd, "/Documents")) exit(7);
    if (context->context_handle || context->stdin_handle || context->stdout_handle || context->stderr_handle) exit(8);
    const uint32_t before = pid();
    yield();
    if (pid() != before || !equal(context, argv[1], "hello world")) exit(9);
    exit(73);
}
