#include "../../kernel/platform/ap_startup_authorization.h"
#include <cassert>
#include <cstdio>

using GraphOS::Platform::ApStartup::fixture_requested;

int main() {
    assert(!fixture_requested(nullptr));
    assert(!fixture_requested(""));
    assert(!fixture_requested("graphos.mode=headless"));
    assert(fixture_requested("graphos.ap_startup=fixture"));
    assert(fixture_requested(" graphos.mode=headless\tgraphos.ap_startup=fixture\r\n"));
    assert(!fixture_requested("graphos.ap_startup"));
    assert(!fixture_requested("graphos.ap_startup="));
    assert(!fixture_requested("graphos.ap_startup=1"));
    assert(!fixture_requested("graphos.ap_startup=fixture_extra"));
    assert(!fixture_requested("xgraphos.ap_startup=fixture"));
    assert(!fixture_requested("graphos.ap_startup=fixture graphos.ap_startup=fixture"));
    assert(!fixture_requested("graphos.ap_startup=fixture graphos.ap_startup=0"));
    assert(!fixture_requested("graphos.ap_startup=0 graphos.ap_startup=fixture"));
    assert(!fixture_requested("graphos.ap_startup=fixture graphos.ap_startup_extra=1"));
    assert(fixture_requested("graphos.ap_startup=execute", true));
    assert(!fixture_requested("graphos.ap_startup=execute"));
    assert(!fixture_requested("graphos.ap_startup=fixture", true));
    assert(!fixture_requested("graphos.ap_startup=execute graphos.ap_startup=fixture", true));
    assert(!fixture_requested("graphos.ap_startup=execute graphos.ap_startup=execute", true));
    assert(fixture_requested("graphos.ap_startup=timeout", true, true));
    assert(!fixture_requested("graphos.ap_startup=timeout"));
    assert(!fixture_requested("graphos.ap_startup=timeout", true));
    assert(!fixture_requested("graphos.ap_startup=timeout", false, true));
    assert(!fixture_requested("graphos.ap_startup=execute", true, true));
    assert(!fixture_requested("graphos.ap_startup=timeout graphos.ap_startup=execute", true, true));
    std::puts("[PASS] AP startup authorization 25/25; preparation, execution and timeout separated");
}
