#ifndef YUANXIANGOS_WEB_STATUS_JSON_H
#define YUANXIANGOS_WEB_STATUS_JSON_H

#include <yuanxiangos/server_snapshot.h>
#include "response.h"

namespace YuanxiangOS::Web {

// Encode only an explicitly authorized, validated server snapshot.
// This function does not perform authentication or grant capabilities.
// Deliberately exclude process identities, network addresses and raw memory.
bool encode_status(const Management::ServerSnapshot& snapshot, BodyBuffer& output);

}
#endif
