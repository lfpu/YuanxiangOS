#include "adapter.h"
#if defined(YUANXIANGOS_LWIP_TCP_TEST)
#include "tcp_test.h"
#endif
#include "platform.h"
#include "../link.h"
#include "../../port.h"

extern "C" {
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/etharp.h"
#include "lwip/pbuf.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
}

namespace YuanxiangOS::Net::Lwip {
namespace {
struct netif interface = {};
bool active = false;
bool dynamic_address = false;
bool link_was_up = false;
uint8_t tx_buffer[Link::MaxFrameBytes];

void log(const char* text) {
    while (*text) {
        for (unsigned attempt = 0; attempt != 10000; ++attempt) {
            if (inb(0x3fd) & 0x20u) {
                outb(0x3f8, static_cast<uint8_t>(*text));
                break;
            }
        }
        ++text;
    }
}

err_t output(struct netif*, struct pbuf* packet) {
    if (!packet || packet->tot_len < 14 || packet->tot_len > sizeof(tx_buffer)) return ERR_BUF;
    const uint16_t length = packet->tot_len;
    if (pbuf_copy_partial(packet, tx_buffer, length, 0) != length) return ERR_BUF;
    return Link::transmit(tx_buffer, length) ? ERR_OK : ERR_IF;
}

err_t setup(struct netif* device) {
    uint8_t mac[6] = {};
    if (!Link::mac_address(mac)) return ERR_IF;
    device->name[0] = 'e';
    device->name[1] = 'n';
    device->hwaddr_len = 6;
    for (unsigned i = 0; i != 6; ++i) device->hwaddr[i] = mac[i];
    device->mtu = 1500;
    device->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    device->output = etharp_output;
    device->linkoutput = output;
    netif_set_hostname(device, "yuanxiangos");
    return ERR_OK;
}

void receive(const uint8_t* frame, uint16_t length) {
    if (!active || !frame || length < 14 || length > Link::MaxFrameBytes) return;
    struct pbuf* packet = pbuf_alloc(PBUF_RAW, length, PBUF_POOL);
    if (!packet) return;
    if (pbuf_take(packet, frame, length) != ERR_OK) {
        pbuf_free(packet);
        return;
    }
    if (interface.input(packet, &interface) != ERR_OK) pbuf_free(packet);
}

void status_changed(struct netif* device) {
    if (ip4_addr_isany_val(*netif_ip4_addr(device))) return;
    char text[16] = {};
    if (ip4addr_ntoa_r(netif_ip4_addr(device), text, sizeof(text))) {
        log("[LWIP] IPv4 address="); log(text); log("\r\n");
        if (ip4addr_ntoa_r(netif_ip4_netmask(device), text, sizeof(text))) {
            log("[LWIP] Netmask="); log(text); log("\r\n");
        }
        if (ip4addr_ntoa_r(netif_ip4_gw(device), text, sizeof(text))) {
            log("[LWIP] Gateway="); log(text); log("\r\n");
        }
        const ip_addr_t* dns = dns_getserver(0);
        if (dns && ipaddr_ntoa_r(dns, text, sizeof(text))) {
            log("[LWIP] DNS="); log(text); log("\r\n");
        }
    }
}
}

bool initialize(uint32_t ip, uint32_t mask, uint32_t router) {
    if (active) return true;
    if (!Link::ready()) return false;
    if (!yuanxiangos_network_random_ready()) {
        log("[LWIP] Disabled: hardware randomness unavailable\r\n");
        return false;
    }
    lwip_init();
    ip4_addr_t a = {}, m = {}, g = {};
    a.addr = lwip_htonl(ip);
    m.addr = lwip_htonl(mask);
    g.addr = lwip_htonl(router);
    if (!netif_add(&interface, &a, &m, &g, nullptr, setup, ethernet_input)) return false;
    netif_set_default(&interface);
    netif_set_status_callback(&interface, status_changed);
    dynamic_address = ip == 0;
    active = true;
    link_was_up = Link::link_up();
    netif_set_up(&interface);
    if (link_was_up) netif_set_link_up(&interface);
    if (dynamic_address && dhcp_start(&interface) != ERR_OK) {
        netif_set_down(&interface);
        netif_remove(&interface);
        active = false;
        return false;
    }
    log(dynamic_address ? "[LWIP] READY DHCP\r\n" : "[LWIP] READY STATIC\r\n");
    return true;
}

bool ready() { return active; }
uint32_t address() {
    return active ? lwip_ntohl(netif_ip4_addr(&interface)->addr) : 0;
}

uint32_t netmask() {
    return active ? lwip_ntohl(netif_ip4_netmask(&interface)->addr) : 0;
}
uint32_t gateway() {
    return active ? lwip_ntohl(netif_ip4_gw(&interface)->addr) : 0;
}
bool connected() {
    return active && netif_is_up(&interface) && netif_is_link_up(&interface);
}

uint64_t wake_delay_ns(uint64_t now_ns) {
    if (!active) return UINT64_MAX;
    if (now_ns==UINT64_MAX) return 0;
    const uint32_t timeout_ms=sys_timeouts_sleeptime();
    // Millisecond timer resolution means the next boundary may be imminent.
    const uint64_t protocol=timeout_ms==SYS_TIMEOUTS_SLEEPTIME_INFINITE ? UINT64_MAX :
        (timeout_ms ? uint64_t(timeout_ms-1u)*1000000ULL : 0);
    const uint64_t receive=Link::wake_delay_ns(now_ns);
    // Link-state observation still lacks a universally verified IRQ source.
    constexpr uint64_t LinkObservationBound=10000000ULL;
    const uint64_t bound=protocol<receive ? protocol : receive;
    return bound<LinkObservationBound ? bound : LinkObservationBound;
}

void poll() {
    if (!active) return;
    const bool up = Link::link_up();
    if (up != link_was_up) {
        link_was_up = up;
        if (up) netif_set_link_up(&interface);
        else netif_set_link_down(&interface);
    }
    Link::poll(receive, 8);
    sys_check_timeouts();
#if defined(YUANXIANGOS_LWIP_TCP_TEST)
    // Only the dedicated test build can start this service. Static mode
    // avoids stale listener bindings after a DHCP address change.
    static bool test_started = false;
    if (!dynamic_address && !test_started && address()) {
        test_started = start_tcp_test();
    }
#endif
}

}
