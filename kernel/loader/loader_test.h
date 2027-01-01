#ifndef YUANXIANGOS_LOADER_TEST_H
#define YUANXIANGOS_LOADER_TEST_H

namespace YuanxiangOS {
namespace Loader {

// Structural validation, segment loading, relocation and rollback tests.
// Execute after successful memory initialization and before GUI startup.
bool self_test();

} // namespace Loader
} // namespace YuanxiangOS

#endif
