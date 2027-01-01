#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/auth_audit.h"

using Audit = YuanxiangOS::Web::AuthAudit;
using Operation = Audit::Operation;
using Outcome = Audit::Outcome;

int main() {
    Audit audit;
    Audit::Record record{};
    assert(audit.count() == 0 && audit.sequence() == 0);
    assert(!audit.read(0, record));
    assert(audit.append(100, 1, 7, Operation::Login, Outcome::Success));
    assert(audit.read(0, record));
    assert(record.sequence == 1 && record.monotonic_ms == 100);
    assert(record.peer == 1 && record.principal == 7);
    assert(record.operation == Operation::Login && record.outcome == Outcome::Success);
    puts("[PASS] Successful authentication metadata");

    for (unsigned value = 2; value <= 6; ++value) {
        assert(audit.append(101, 2, 99, Operation::Login, static_cast<Outcome>(value)));
        assert(audit.read(audit.count() - 1, record));
        assert(record.principal == 0 && record.peer == 2);
    }
    puts("[PASS] Failed attempts cannot claim authenticated identity");

    const uint64_t sequence = audit.sequence();
    assert(!audit.append(102, 1, 7, static_cast<Operation>(0), Outcome::Success));
    assert(!audit.append(102, 1, 7, static_cast<Operation>(255), Outcome::Success));
    assert(!audit.append(102, 1, 7, Operation::Login, static_cast<Outcome>(0)));
    assert(!audit.append(102, 1, 7, Operation::Login, static_cast<Outcome>(255)));
    assert(audit.sequence() == sequence);
    puts("[PASS] Invalid operation and outcome rejected");

    Audit ring;
    for (uint32_t i = 0; i < Audit::Capacity + 17; ++i)
        assert(ring.append(i, i, 7, Operation::Validate, Outcome::Success));
    assert(ring.count() == Audit::Capacity);
    assert(ring.overwritten() == 17);
    assert(ring.sequence() == Audit::Capacity + 17);
    for (uint32_t i = 0; i < Audit::Capacity; ++i) {
        assert(ring.read(i, record));
        assert(record.sequence == i + 18);
        assert(record.monotonic_ms == i + 17);
        assert(record.peer == i + 17);
    }
    puts("[PASS] Bounded ring preserves ordering and reports overwritten records");

    assert(!ring.read(Audit::Capacity, record));
    assert(record.sequence == 0 && record.principal == 0 && record.peer == 0);
    assert(!ring.read(UINT32_MAX, record));
    puts("[PASS] Invalid reads clear output");

    assert(ring.append(0, 0, 99, Operation::Disable, Outcome::ClockFailure));
    assert(ring.read(Audit::Capacity - 1, record));
    assert(record.monotonic_ms == 0 && record.principal == 0);
    assert(record.outcome == Outcome::ClockFailure);
    assert(record.sequence == Audit::Capacity + 18);
    puts("[PASS] Clock failure remains auditable without trusting timestamp order");
    puts("Web authentication audit: PASS 6/6");
    return 0;
}
