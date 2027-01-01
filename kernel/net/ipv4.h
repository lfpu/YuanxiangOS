#ifndef YUANXIANGOS_NET_IPV4_H
#define YUANXIANGOS_NET_IPV4_H

#include <stdint.h>

namespace YuanxiangOS::Net::IPv4 {

// Addresses are numeric network-order values: 10.0.2.15 is 0x0a00020f.
// Calls run in kernel main context only. Address zero disables IPv4 replies.
void configure(uint32_t address, uint32_t netmask, uint32_t gateway);
// Enable static IPv4 using net.ipv4=A.B.C.D/prefix (1..32).
// Missing, malformed or duplicate options leave IPv4 disabled.
bool configure_from_boot(const char* command_line);
// Explicitly request DHCP using net.dhcp=1. Reject duplicate DHCP options
// and configurations that also specify a static IPv4 address.
bool dhcp_requested(const char* command_line);
// True only when no explicit network address configuration was supplied.
bool default_dhcp_requested(const char* command_line);
uint32_t address();
uint32_t netmask();
uint32_t gateway();
void poll();

}
#endif
