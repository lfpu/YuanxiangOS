#ifndef YUANXIANGOS_VFS_EMBEDDED_FS_H
#define YUANXIANGOS_VFS_EMBEDDED_FS_H

#include "vfs.h"

namespace YuanxiangOS::Vfs::EmbeddedFs {

// Mount the existing immutable embedded filesystem as the VFS root.
// Call after FS::init() publishes the boot application modules.
bool initialize();

}
#endif
