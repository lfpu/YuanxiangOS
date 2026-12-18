#ifndef GRAPHOS_LOADER_TEST_H
#define GRAPHOS_LOADER_TEST_H

namespace GraphOS {
namespace Loader {

// Structural validation, segment loading, relocation and rollback tests.
// Execute after successful memory initialization and before GUI startup.
bool self_test();

} // namespace Loader
} // namespace GraphOS

#endif
