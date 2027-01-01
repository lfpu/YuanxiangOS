#ifndef YUANXIANGOS_WEB_STATUS_PROVIDER_H
#define YUANXIANGOS_WEB_STATUS_PROVIDER_H

#include "status_json.h"

namespace YuanxiangOS::Web {

// Read-only bridge to the existing Server Manager snapshot interface.
// Both principal authorization and the underlying transport authorization
// must succeed. No capability is created or inferred from a session token.
class StatusProvider {
public:
    using Authorize = bool (*)(void*, uint32_t);

    StatusProvider(Management::SnapshotOperations operations,
                   Authorize authorize, void* context)
        : operations_(operations), authorize_(authorize), context_(context) {}

    bool collect(uint32_t principal, BodyBuffer& output) const {
        output.clear();
        if (!principal || !authorize_ || !authorize_(context_, principal)) return false;
        Management::ServerSnapshot snapshot{};
        if (Management::collect_snapshot(operations_, snapshot) != 0) return false;
        return encode_status(snapshot, output);
    }

private:
    Management::SnapshotOperations operations_;
    Authorize authorize_;
    void* context_;
};

}
#endif
