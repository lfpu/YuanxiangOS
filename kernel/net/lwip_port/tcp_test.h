#ifndef YUANXIANGOS_LWIP_TCP_TEST_H
#define YUANXIANGOS_LWIP_TCP_TEST_H

namespace YuanxiangOS::Net::Lwip {

// Development-only service, explicitly enabled by a separate build option.
// This is a TCP transport test, not an SSH server or remote shell.
bool start_tcp_test();

}
#endif
