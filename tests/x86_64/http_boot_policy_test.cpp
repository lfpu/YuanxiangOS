#include "../../kernel/net/lwip_port/http_boot_policy.h"
#include <cassert>
#include <cstdio>

using namespace GraphOS::Net::HttpPolicy;

int main() {
    static_assert(Port == 8080, "Fixed HTTP listener port");
    assert(parse(nullptr) == Mode::Disabled);
    assert(parse("") == Mode::Disabled);
    assert(parse("graphos.mode=headless") == Mode::Disabled);
    assert(parse("graphos.http=off") == Mode::Disabled);
    assert(parse("graphos.http=on") == Mode::Enabled);
    assert(parse("graphos.mode=desktop\tgraphos.http=on\r\n") == Mode::Enabled);
    assert(parse("graphos.http=on graphos.http=off") == Mode::Invalid);
    assert(parse("graphos.http=off graphos.http=on") == Mode::Invalid);
    assert(parse("graphos.http=on graphos.http=on") == Mode::Invalid);
    assert(parse("graphos.http=off graphos.http=off") == Mode::Invalid);
    assert(parse("graphos.http") == Mode::Invalid);
    assert(parse("graphos.http=") == Mode::Invalid);
    assert(parse("graphos.http=ON") == Mode::Invalid);
    assert(parse("graphos.http=1") == Mode::Invalid);
    assert(parse("graphos.http=onward") == Mode::Invalid);
    assert(parse("graphos.http=8080") == Mode::Invalid);
    assert(parse("graphos.https=on") == Mode::Disabled);
    assert(parse("graphos.http_port=80") == Mode::Disabled);
    assert(parse("other=graphos.http=on") == Mode::Disabled);
    std::puts("PASS: HTTP default-off boot policy, explicit opt-in, fixed port and duplicate/conflicting token rejection");
}
