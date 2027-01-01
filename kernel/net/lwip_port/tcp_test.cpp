#include "tcp_test.h"
#include "adapter.h"
#include "../../port.h"

extern "C" {
#include "lwip/tcp.h"
#include "lwip/pbuf.h"
#include "lwip/ip_addr.h"
}

namespace YuanxiangOS::Net::Lwip {
namespace {
constexpr uint16_t TestPort = 18080;
constexpr unsigned MaxConnections = 2;
constexpr uint16_t MaxEchoBytes = 1460;
constexpr unsigned IdlePollLimit = 15;

struct Session {
    struct tcp_pcb* pcb;
    unsigned idle_polls;
};
Session sessions[MaxConnections] = {};
struct tcp_pcb* listener = nullptr;
uint8_t echo_buffer[MaxEchoBytes];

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

void release(Session* session) {
    if (session) {
        session->pcb = nullptr;
        session->idle_polls = 0;
    }
}

void connection_error(void* argument, err_t) {
    release(static_cast<Session*>(argument));
}

err_t abort_connection(Session* session, struct tcp_pcb* pcb) {
    tcp_arg(pcb, nullptr);
    tcp_err(pcb, nullptr);
    release(session);
    tcp_abort(pcb);
    return ERR_ABRT;
}

err_t idle_poll(void* argument, struct tcp_pcb* pcb) {
    auto* session = static_cast<Session*>(argument);
    if (!session || session->pcb != pcb) return abort_connection(session, pcb);
    if (++session->idle_polls >= IdlePollLimit) return abort_connection(session, pcb);
    return ERR_OK;
}

err_t received(void* argument, struct tcp_pcb* pcb, struct pbuf* packet, err_t error) {
    auto* session = static_cast<Session*>(argument);
    if (!session || session->pcb != pcb || error != ERR_OK) {
        if (packet) pbuf_free(packet);
        return abort_connection(session, pcb);
    }
    session->idle_polls = 0;
    if (!packet) {
        tcp_arg(pcb, nullptr);
        tcp_err(pcb, nullptr);
        tcp_recv(pcb, nullptr);
        tcp_poll(pcb, nullptr, 0);
        if (tcp_close(pcb) != ERR_OK) return abort_connection(session, pcb);
        release(session);
        log("[TCP-TEST] CLOSED\r\n");
        return ERR_OK;
    }
    const uint16_t length = packet->tot_len;
    if (!length || length > MaxEchoBytes) {
        pbuf_free(packet);
        return abort_connection(session, pcb);
    }
    // ERR_MEM leaves pbuf ownership with lwIP for a later retry.
    if (tcp_sndbuf(pcb) < length) return ERR_MEM;
    if (pbuf_copy_partial(packet, echo_buffer, length, 0) != length) {
        pbuf_free(packet);
        return abort_connection(session, pcb);
    }
    const err_t result = tcp_write(pcb, echo_buffer, length, TCP_WRITE_FLAG_COPY);
    if (result == ERR_MEM) return ERR_MEM;
    if (result != ERR_OK) {
        pbuf_free(packet);
        return abort_connection(session, pcb);
    }
    tcp_recved(pcb, length);
    pbuf_free(packet);
    tcp_output(pcb);
    log("[TCP-TEST] ECHO\r\n");
    return ERR_OK;
}

err_t accepted(void*, struct tcp_pcb* pcb, err_t error) {
    if (!pcb) return ERR_VAL;
    if (error != ERR_OK) { tcp_abort(pcb); return ERR_ABRT; }
    for (auto& session : sessions) {
        if (session.pcb) continue;
        session.pcb = pcb;
        session.idle_polls = 0;
        tcp_arg(pcb, &session);
        tcp_recv(pcb, received);
        tcp_err(pcb, connection_error);
        tcp_poll(pcb, idle_poll, 4);
        log("[TCP-TEST] ACCEPTED\r\n");
        return ERR_OK;
    }
    tcp_abort(pcb);
    return ERR_ABRT;
}
}

bool start_tcp_test() {
    if (listener) return true;
    if (!ready() || !address()) return false;
    struct tcp_pcb* pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (!pcb) return false;
    ip_addr_t local = {};
    ip_addr_set_ip4_u32(&local, lwip_htonl(address()));
    if (tcp_bind(pcb, &local, TestPort) != ERR_OK) {
        tcp_abort(pcb);
        return false;
    }
    listener = tcp_listen(pcb);
    if (!listener) {
        tcp_abort(pcb);
        return false;
    }
    tcp_accept(listener, accepted);
    log("[TCP-TEST] LISTEN 18080\r\n");
    return true;
}
}
