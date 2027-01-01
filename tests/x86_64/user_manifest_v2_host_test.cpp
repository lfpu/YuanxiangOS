#include "../../kernel/loader/user_manifest.h"
#include "../../kernel/loader/supervised_manifest.h"
#include <cstdio>
#include <fstream>
#include <vector>
#include <cstring>

using YuanxiangOS::Loader::UserManifest;
namespace U = YuanxiangOS::UserABI;

int main(int argc, char** argv) {
    if (argc < 2 || !UserManifest::self_test()) return 1;
    std::puts("[PASS] Manifest V2 validator self-test");
    unsigned passed = 0;
    std::vector<uint32_t> ids;
    for (int i = 1; i < argc; ++i) {
        std::ifstream input(argv[i], std::ios::binary | std::ios::ate);
        if (!input) return 2;
        const auto size = input.tellg();
        if (size <= 0 || size > 16 * 1024 * 1024) return 3;
        std::vector<unsigned char> bytes(static_cast<size_t>(size));
        input.seekg(0);
        if (!input.read(reinterpret_cast<char*>(bytes.data()), size)) return 4;
        U::Manifest manifest{};
        if (!UserManifest::read(bytes.data(), static_cast<uint32_t>(bytes.size()), manifest)) {
            std::fprintf(stderr, "[FAIL] Manifest parse: %s\n", argv[i]);
            return 5;
        }
        for (auto id : ids) if (id == manifest.app_id) return 6;
        ids.push_back(manifest.app_id);
        using YuanxiangOS::Loader::validate_supervised_manifest;
        const auto* image = bytes.data();
        const auto image_size = static_cast<uint32_t>(bytes.size());
        const bool supervised = manifest.launch_policy == U::LaunchPolicy::SupervisorOnly;
        if (validate_supervised_manifest(image, image_size, manifest.app_id,
                manifest.application_type) != supervised) return 10;
        if (validate_supervised_manifest(image, image_size, manifest.app_id + 1,
                manifest.application_type)) return 11;
        for (auto type : {U::ApplicationType::Gui, U::ApplicationType::Cli,
                          U::ApplicationType::Service, U::ApplicationType::DualMode,
                          U::ApplicationType::Internal, U::ApplicationType::Diagnostic}) {
            const bool expected = supervised && type == manifest.application_type;
            if (validate_supervised_manifest(image, image_size, manifest.app_id, type) != expected)
                return 12;
        }
        size_t offset = bytes.size();
        unsigned matches = 0;
        for (size_t j = 0; j + sizeof(manifest) <= bytes.size(); ++j) {
            if (!std::memcmp(bytes.data() + j, &manifest, sizeof(manifest))) {
                offset = j;
                ++matches;
            }
        }
        if (matches != 1) return 7;
        auto invalid = manifest;
        invalid.manifest_version = 1;
        std::memcpy(bytes.data() + offset, &invalid, sizeof(invalid));
        U::Manifest rejected{};
        if (UserManifest::read(bytes.data(), static_cast<uint32_t>(bytes.size()), rejected)) return 8;
        invalid = manifest;
        invalid.reserved = 1;
        std::memcpy(bytes.data() + offset, &invalid, sizeof(invalid));
        if (UserManifest::read(bytes.data(), static_cast<uint32_t>(bytes.size()), rejected)) return 9;
        std::printf("[PASS] %s: id=%u type=%u modes=%u; V1 and reserved-field rejection\n", argv[i], manifest.app_id, static_cast<unsigned>(manifest.application_type), manifest.execution_modes);
        ++passed;
    }
    std::printf("[PASS] Manifest V2 binary validation: %u/%u\n", passed, static_cast<unsigned>(argc - 1));
    return 0;
}
