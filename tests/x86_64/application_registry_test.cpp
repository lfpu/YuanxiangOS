#include "../../kernel/loader/application_execution_policy.h"
#include "../../kernel/loader/shell_command_resolver.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

using namespace YuanxiangOS;
using namespace YuanxiangOS::Loader;
namespace U = YuanxiangOS::UserABI;

struct Fixture {
    std::vector<uint8_t> bytes;
    FS::Entry file{};
    size_t offset = 0;
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    explicit Fixture(const char* path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        assert(input);
        const auto size = input.tellg();
        assert(size > 0 && size <= 4 * 1024 * 1024);
        bytes.resize(static_cast<size_t>(size));
        input.seekg(0);
        assert(input.read(reinterpret_cast<char*>(bytes.data()), size));
        file = {path, bytes.data(), static_cast<uint32_t>(bytes.size()), false, nullptr, 0};
        U::Manifest manifest{};
        assert(UserManifest::read(file.data, file.size, manifest));
        unsigned matches = 0;
        for (size_t i = 0; i + sizeof(manifest) <= bytes.size(); ++i) {
            if (!std::memcmp(bytes.data() + i, &manifest, sizeof(manifest))) {
                offset = i;
                ++matches;
            }
        }
        assert(matches == 1);
    }

    U::Manifest manifest() const {
        U::Manifest result{};
        std::memcpy(&result, bytes.data() + offset, sizeof(result));
        return result;
    }

    void set(const U::Manifest& manifest) {
        std::memcpy(bytes.data() + offset, &manifest, sizeof(manifest));
    }
};

static void command(char* output, const char* value) {
    assert(std::strlen(value) < U::ManifestCommandCapacity);
    std::memset(output, 0, U::ManifestCommandCapacity);
    std::strcpy(output, value);
}

// Derive metadata-only host test fixtures from a real validated ELF.
// These modified fixtures are never executed or included in boot images.
static U::Manifest cli(Fixture& fixture, AppId id, const char* name) {
    auto m = fixture.manifest();
    m.app_id = id;
    m.flags = 0;
    m.default_width = m.default_height = m.compact_width = m.compact_height = 0;
    std::memset(m.window_title, 0, sizeof(m.window_title));
    m.application_type = U::ApplicationType::Cli;
    m.execution_modes = U::CliMode;
    m.launch_policy = U::LaunchPolicy::MultipleInstances;
    m.max_arguments = 3;
    m.alias_count = 0;
    std::memset(m.aliases, 0, sizeof(m.aliases));
    command(m.command, name);
    assert(UserManifest::validate(m));
    return m;
}

static void registration(const char* gui_path, const char* service_path) {
    ApplicationRegistry registry;
    Fixture gui(gui_path), service(service_path), duplicate(gui_path);
    AppId id = 999;
    const auto gm = gui.manifest();
    const auto sm = service.manifest();
    assert(registry.register_executable(gui.file, &id) == Result::Ok && id == gm.app_id);
    const auto* entry = registry.find(id);
    assert(entry && registry.at(0) == entry && registry.verify_identity(*entry));
    assert(registry.find_executable(&gui.file) == entry);
    assert(registry.find_command(gm.command) == entry);
    assert(registry.register_executable(gui.file, &id) == Result::Duplicate && id == 0);
    assert(registry.register_executable(duplicate.file) == Result::Duplicate);
    assert(registry.register_executable(service.file) == Result::Ok);
    assert(registry.count() == 2 && !registry.at(2));
    assert(!registry.find_command(nullptr) && !registry.find_command("") && !registry.find_command("unknown-command"));
    assert(ApplicationExecutionPolicy::ordinary(registry, gm.app_id, U::GuiMode, 0) == Result::Ok);
    assert(ApplicationExecutionPolicy::ordinary(registry, gm.app_id, U::CliMode, 0) == Result::Unsupported);
    assert(ApplicationExecutionPolicy::ordinary(registry, sm.app_id, U::GuiMode, 0) == Result::PermissionDenied);
    assert(ApplicationExecutionPolicy::ordinary(registry, sm.app_id, U::ServiceMode, 0) == Result::PermissionDenied);
    assert(ApplicationExecutionPolicy::supervisor_identity_matches(registry, sm.app_id, sm.application_type, &service.file));
    assert(!ApplicationExecutionPolicy::supervisor_identity_matches(registry, sm.app_id, sm.application_type, &gui.file));
    assert(!ApplicationExecutionPolicy::supervisor_identity_matches(registry, sm.app_id, U::ApplicationType::Internal, &service.file));
    auto forged = *entry;
    assert(!registry.verify_identity(forged));
    gui.bytes.back() ^= 1;
    assert(!registry.verify_identity(*entry));
    assert(ApplicationExecutionPolicy::ordinary(registry, gm.app_id, U::GuiMode, 0) == Result::PermissionDenied);
    gui.bytes.back() ^= 1;
    assert(registry.verify_identity(*entry));
    --gui.file.size;
    assert(!registry.verify_identity(*entry));
    ++gui.file.size;
    assert(registry.verify_identity(*entry));
    std::puts("[PASS] Real ELF registration, shared command lookup, supervisor isolation and executable identity");
}

static void namespace_conflicts(const char* gui_path) {
    ApplicationRegistry registry;
    Fixture gui(gui_path), first(gui_path), second(gui_path), third(gui_path);
    const auto gm = gui.manifest();
    assert(registry.register_executable(gui.file) == Result::Ok);
    auto m = cli(first, 1000, "example-cli");
    m.alias_count = 1;
    command(m.aliases[0], "example");
    first.set(m);
    assert(registry.register_executable(first.file) == Result::Ok);
    assert(registry.find_command("example") == registry.find(1000));
    assert(ApplicationExecutionPolicy::ordinary(registry, 1000, U::CliMode, 3) == Result::Ok);
    assert(ApplicationExecutionPolicy::ordinary(registry, 1000, U::CliMode, 4) == Result::InvalidArgument);
    assert(ApplicationExecutionPolicy::ordinary(registry, 1000, U::GuiMode, 0) == Result::Unsupported);
    assert(ApplicationExecutionPolicy::ordinary(registry, 1000, U::GuiMode | U::CliMode, 0) == Result::PermissionDenied);
    assert(ApplicationExecutionPolicy::ordinary(registry, 9999, U::CliMode, 0) == Result::NotFound);
    auto conflict = cli(second, 1001, "example");
    second.set(conflict);
    assert(registry.register_executable(second.file) == Result::Duplicate);
    command(conflict.command, "new-command");
    conflict.alias_count = 1;
    command(conflict.aliases[0], "example-cli");
    second.set(conflict);
    assert(registry.register_executable(second.file) == Result::Duplicate);
    auto cross = cli(third, 1002, gm.command);
    third.set(cross);
    assert(registry.register_executable(third.file) == Result::Duplicate);
    command(cross.command, "different");
    cross.alias_count = 1;
    command(cross.aliases[0], gm.command);
    third.set(cross);
    assert(registry.register_executable(third.file) == Result::Duplicate);
    assert(registry.count() == 2);
    std::puts("[PASS] Primary/alias collisions across GUI and CLI, execution modes and argument limits");
}

static void capacity(const char* gui_path) {
    ApplicationRegistry registry;
    std::vector<Fixture*> fixtures;
    for (uint32_t i = 0; i <= ApplicationRegistry::Capacity; ++i) {
        auto* f = new Fixture(gui_path);
        fixtures.push_back(f);
        char name[32]{};
        std::snprintf(name, sizeof(name), "test-cli-%u", i);
        f->set(cli(*f, 2000 + i, name));
        assert(registry.register_executable(f->file) == (i < ApplicationRegistry::Capacity ? Result::Ok : Result::CapacityExceeded));
    }
    assert(registry.count() == ApplicationRegistry::Capacity);
    for (uint32_t i = 0; i < registry.count(); ++i) {
        assert(registry.at(i) == registry.find(2000 + i));
        assert(registry.verify_identity(*registry.at(i)));
    }
    assert(!registry.find(2000 + ApplicationRegistry::Capacity));
    FS::Entry invalid{};
    assert(registry.register_executable(invalid) == Result::InvalidArgument);
    for (auto* f : fixtures) delete f;
    std::puts("[PASS] Fixed capacity, stable entries, invalid input and transactional rejection");
}

namespace {
const FS::Entry* resolver_gui = nullptr;
const FS::Entry* resolver_cli = nullptr;
const FS::Entry* resolver_service = nullptr;
}

namespace FS {
const Entry* find(const char* path) {
    if (!path) return nullptr;
    if (!std::strcmp(path, "/Applications/Terminal.xap")) return resolver_gui;
    if (!std::strcmp(path, "/Applications/Example.xap")) return resolver_cli;
    if (!std::strcmp(path, "/Applications/SSHService.xap")) return resolver_service;
    return nullptr;
}
}

static void command_resolution(const char* gui_path, const char* service_path) {
    ApplicationRegistry registry;
    Fixture gui(gui_path), service(service_path), example(gui_path);
    auto m = cli(example, 1000, "example-cli");
    m.alias_count = 1;
    command(m.aliases[0], "example");
    example.set(m);
    assert(registry.register_executable(gui.file) == Result::Ok);
    assert(registry.register_executable(service.file) == Result::Ok);
    assert(registry.register_executable(example.file) == Result::Ok);
    resolver_gui = &gui.file;
    resolver_cli = &example.file;
    resolver_service = &service.file;
    const auto check = [&](const char* line, const char* cwd, Result expected, AppId expected_id, uint32_t expected_mode) {
        Shell::Arguments args{};
        assert(args.parse(line) == Shell::ParseResult::Ok);
        AppId id = 999;
        uint32_t mode = 999;
        assert(ShellCommandResolver::resolve(registry, args, cwd, id, mode) == expected);
        assert(id == expected_id && mode == expected_mode);
    };
    check("example-cli a", "/", Result::Ok, 1000, U::CliMode);
    check("example 'hello world'", "/", Result::Ok, 1000, U::CliMode);
    check("Example", "/Documents", Result::Ok, 1000, U::CliMode);
    check("Example.xap", "/", Result::Ok, 1000, U::CliMode);
    check("Example.gapp", "/", Result::NotFound, 0, 0);
    check("/Applications/Example.gapp", "/", Result::NotFound, 0, 0);
    check("Example.xap.txt", "/", Result::NotFound, 0, 0);
    check("/Applications/Example.xap", "/Documents", Result::Ok, 1000, U::CliMode);
    check("./Example.xap", "/Applications", Result::Ok, 1000, U::CliMode);
    check("../Applications/Example.xap", "/Documents", Result::Ok, 1000, U::CliMode);
    check("Terminal.xap", "/", Result::Ok, gui.manifest().app_id, U::GuiMode);
    check("Terminal.xap arg", "/", Result::InvalidArgument, 0, 0);
    check("example a b c d", "/", Result::InvalidArgument, 0, 0);
    check("SSHService.xap", "/", Result::PermissionDenied, 0, 0);
    check("/Applications/SSHService.xap", "/", Result::PermissionDenied, 0, 0);
    check("missing-command", "/", Result::NotFound, 0, 0);
    example.bytes.back() ^= 1;
    check("example", "/", Result::PermissionDenied, 0, 0);
    resolver_gui = resolver_cli = resolver_service = nullptr;
    std::puts("[PASS] Dynamic command and alias resolution, PATH, explicit paths and execution policy");
}

int main(int argc, char** argv) {
    assert(argc == 3);
    registration(argv[1], argv[2]);
    namespace_conflicts(argv[1]);
    capacity(argv[1]);
    command_resolution(argv[1], argv[2]);
    std::puts("[PASS] Application Registry and execution policy host acceptance 4/4");
}
