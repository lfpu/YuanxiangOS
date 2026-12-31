#ifndef GRAPHOS_WEB_STATUS_JSON_H
#define GRAPHOS_WEB_STATUS_JSON_H

#include <graphos/server_snapshot.h>
#include "response.h"

namespace GraphOS::Web {

// Encode only an explicitly authorized, validated server snapshot.
// This function does not perform authentication or grant capabilities.
// Deliberately exclude process identities, network addresses and raw memory.
bool encode_status(const Management::ServerSnapshot& snapshot, BodyBuffer& output);

}
#endif
