#ifndef GRAPHOS_VFS_EMBEDDED_FS_H
#define GRAPHOS_VFS_EMBEDDED_FS_H

#include "vfs.h"

namespace GraphOS::Vfs::EmbeddedFs {

// Mount the existing immutable embedded filesystem as the VFS root.
// Call after FS::init() publishes the boot application modules.
bool initialize();

}
#endif
