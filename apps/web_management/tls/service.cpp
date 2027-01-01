#include <yuanxiangos/user_manifest.h>
YUANXIANGOS_SUPERVISED_MANIFEST(102, "Web Management", Service, ServiceMode);
#if !defined(YUANXIANGOS_WEB_MANAGEMENT_FIXTURE)
#error Web management service is currently restricted to isolated acceptance builds
#endif

#include <new>
#include <yuanxiangos/web_management.h>
#include <yuanxiangos/network.h>
#include <yuanxiangos/random.h>
#include <yuanxiangos/server_snapshot.h>
#include "server_context.h"
#include "socket_io.h"
#include "request_driver.h"

namespace U = YuanxiangOS::UserABI;
namespace N = YuanxiangOS::UserABI::Network;
namespace C = YuanxiangOS::WebConfiguration;
namespace W = YuanxiangOS::Web;
namespace T = YuanxiangOS::Web::TLS;

extern "C" size_t yuanxiangos_tls_heap_used() noexcept;
extern "C" int yuanxiangos_tls_time_ready(void);
extern "C" bool yuanxiangos_web_fixture_time(uint64_t* epoch, uint64_t* monotonic_ms);

namespace {
// Explicitly constructed persistent state; no global constructor dependency.
struct ServiceStorage {
    C::Configuration configuration{};
    W::AuthPolicy auth;
    T::ServerContext tls;
    uint32_t principal = 0;
};

alignas(ServiceStorage) static unsigned char service_storage[sizeof(ServiceStorage)];
alignas(W::RequestHandler) static unsigned char handler_storage[sizeof(W::RequestHandler)];

struct PeerContext {
    uint32_t socket;
    T::ServerContext* tls;
};

uint32_t ticks(void*) { return U::ticks(); }

int32_t wait_socket(void* context, uint32_t events, uint32_t timeout) {
    return N::wait(static_cast<PeerContext*>(context)->socket, events, timeout);
}

bool authorize_status(void* context, uint32_t principal) {
    const auto& service = *static_cast<ServiceStorage*>(context);
    return principal != 0 && principal == service.principal;
}

bool entropy(void*, uint8_t* output, size_t bytes) {
    return output && bytes && bytes <= 256 &&
        U::get_random(output, static_cast<uint32_t>(bytes)) == static_cast<int32_t>(bytes);
}

bool observe_security(void* opaque, bool& trusted_utc, uint64_t& monotonic_ms) {
    const auto& context = *static_cast<PeerContext*>(opaque);
    uint64_t epoch = 0;
    trusted_utc = yuanxiangos_web_fixture_time(&epoch, &monotonic_ms) &&
                  context.tls->permits(true, epoch);
    return trusted_utc;
}

bool serve_connection(uint32_t socket, T::ServerContext& tls,
                      W::RequestHandler& handler) {
    uint64_t epoch = 0, monotonic_ms = 0;
    if (!yuanxiangos_web_fixture_time(&epoch, &monotonic_ms) || !tls.permits(true, epoch)) {
        handler.cancel_delivery(false, monotonic_ms);
        return false;
    }
    N::Peer peer{};
    if (N::peer(socket, peer) != 0 || !peer.address) return false;
    WOLFSSL* ssl = tls.create_connection(true, epoch);
    if (!ssl) return false;
    bool completed = false;
    {
        T::SocketIo io(socket);
        if (io.bind(ssl)) {
            PeerContext context{socket, &tls};
            T::Connection connection(ssl);
            T::WaitPolicy wait({ticks, wait_socket}, &context);
            T::ConnectionDriver driver(connection, wait, ticks, &context);
            T::RequestDriver request(driver, handler, observe_security, &context,
                                     peer.address, entropy, nullptr, true);
            completed = request.run();
        }
    }
    wolfSSL_free(ssl);
    return completed;
}
}

namespace {

void log(const char* text) {
    size_t length = 0;
    while (text[length]) ++length;
    U::invoke(U::Call::WriteLog, reinterpret_cast<uintptr_t>(text), length);
}

bool initialize(ServiceStorage& service) {
    auto& config = service.configuration;
    // The authenticated executable receives inspection, never control authority.
    if (U::invoke(U::Call::ServiceControl, 0, 0) != U::PermissionDenied)
        return false;
    // A failed user copy must not consume the provisioned configuration.
    if (U::invoke(U::Call::WebGetConfiguration, 0, sizeof(config)) != U::BadAddress)
        return false;
    if (U::WebManagement::get_configuration(config) != 0 || !C::valid(config))
        return false;
    // Verify one-shot semantics without modifying the acquired configuration.
    if (U::invoke(U::Call::WebGetConfiguration, 0, sizeof(config)) != U::PermissionDenied)
        return false;
    uint64_t epoch = 0, monotonic_ms = 0;
    if (!yuanxiangos_web_fixture_time(&epoch, &monotonic_ms)) return false;
    W::Credential credential{};
    credential.version = W::Credential::Version;
    credential.principal = config.principal;
    credential.iterations = config.iterations;
    for (size_t i = 0; i < sizeof(credential.salt); ++i) credential.salt[i] = config.salt[i];
    for (size_t i = 0; i < sizeof(credential.verifier); ++i) credential.verifier[i] = config.verifier[i];
    service.principal = config.principal;
    const bool ready = service.auth.configure_audited(credential, monotonic_ms) &&
                       service.tls.configure(config, true, epoch);
    W::secure_clear(&credential, sizeof(credential));
    C::clear(config);
    return ready;
}

uint32_t serve(ServiceStorage& service) {
    W::StatusProvider provider(YuanxiangOS::Management::user_snapshot_transport(), authorize_status, &service);
    auto* handler = new (handler_storage) W::RequestHandler(service.auth, provider);
    uint32_t result = 0;
    const int32_t opened = N::open();
    if (opened <= 0) {
        handler->~RequestHandler();
        return 31;
    }
    const uint32_t listener = static_cast<uint32_t>(opened);
    if (N::listen(listener, C::Port) != 0) {
        N::close(listener);
        handler->~RequestHandler();
        return 32;
    }
    log("[WEB-MANAGEMENT] FIXTURE LISTEN 8443\n");
    // Bounded fixture lifetime. No production daemon restart policy yet.
    const uint32_t started = U::ticks();
    constexpr uint32_t LifetimeTicks = 12000;
    constexpr unsigned MaxConnections = 32;
    unsigned connections = 0;
    while (U::ticks() - started < LifetimeTicks && connections < MaxConnections) {
        uint64_t epoch = 0, monotonic_ms = 0;
        if (!yuanxiangos_web_fixture_time(&epoch, &monotonic_ms) || !service.tls.permits(true, epoch)) {
            handler->cancel_delivery(false, monotonic_ms);
            result = 33;
            break;
        }
        const int32_t events = N::wait(listener, N::Acceptable, 100);
        if (events == N::TimedOut || events == U::WouldBlock || events == 0) continue;
        if (events < 0 || !(events & N::Acceptable)) { result = 34; break; }
        const int32_t accepted = N::accept(listener);
        if (accepted == U::WouldBlock) continue;
        if (accepted <= 0) { result = 35; break; }
        ++connections;
        const uint32_t socket = static_cast<uint32_t>(accepted);
        const size_t baseline = yuanxiangos_tls_heap_used();
        const bool completed = serve_connection(socket, service.tls, *handler);
        if (completed) {
            if (N::finish(socket) != 0) N::close(socket);
        } else {
            N::close(socket);
        }
        handler->clear();
        if (yuanxiangos_tls_heap_used() != baseline) { result = 36; break; }
        log(completed ? "[WEB-MANAGEMENT] REQUEST COMPLETE\n" : "[WEB-MANAGEMENT] REQUEST REJECTED\n");
    }
    N::close(listener);
    handler->~RequestHandler();
    return result;
}

}

extern "C" [[noreturn]] __attribute__((section(".text.start"))) void _start() {
    if (U::abi_version() != U::Version) U::exit(20);
    auto* service = new (service_storage) ServiceStorage();
    uint32_t result = 0;
    const bool initialized = wolfSSL_Init() == WOLFSSL_SUCCESS;
    if (!initialized) result = 21;
    else if (!initialize(*service)) result = 22;
    else result = serve(*service);
    C::clear(service->configuration);
    service->~ServiceStorage();
    if (initialized && wolfSSL_Cleanup() != WOLFSSL_SUCCESS) result = 23;
    if (yuanxiangos_tls_heap_used() != 0) result = 24;
    W::secure_clear(service_storage, sizeof(service_storage));
    W::secure_clear(handler_storage, sizeof(handler_storage));
    if (!result) log("[WEB-MANAGEMENT] FIXTURE LIFECYCLE PASS\n");
    U::exit(result);
}
