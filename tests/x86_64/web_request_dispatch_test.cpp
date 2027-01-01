#include <assert.h>
#include <stdio.h>
#include "../../apps/web_management/request_dispatch.h"

using namespace YuanxiangOS::Web;
using Result = RequestDispatcher::Result;

// Host-only policy fixture; real PBKDF2 is covered separately.
bool YuanxiangOS::Web::verify_password(const Credential& credential,
                                  const uint8_t* password, size_t bytes) {
    return valid_credential(credential) && password && bytes == 1 && password[0] == 42;
}

struct Fixture {
    unsigned random_calls = 0;
    unsigned status_calls = 0;
    bool permitted = false;
};

static bool random_fixture(void* context, uint8_t* output, size_t bytes) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.random_calls;
    for (size_t i = 0; i < bytes; ++i)
        output[i] = static_cast<uint8_t>(f.random_calls + i);
    return true;
}

static bool status_fixture(void* context, uint32_t principal) {
    auto& f = *static_cast<Fixture*>(context);
    ++f.status_calls;
    return principal == 7 && f.permitted;
}

int main() {
    AuthPolicy auth;
    RequestDispatcher dispatcher(auth);
    RequestDispatcher::Response response;
    Request request;
    Fixture fixture;
    TransportContext transport{};
    Credential credential{};
    credential.version = Credential::Version;
    credential.principal = 7;
    credential.iterations = Credential::Iterations;
    credential.salt[0] = 1;
    credential.verifier[0] = 1;
    assert(auth.configure(credential));

    const auto dispatch = [&]() {
        return dispatcher.dispatch(request, transport, random_fixture, &fixture,
                                   status_fixture, &fixture, response);
    };

    request.route = Route::Index;
    assert(dispatch() == Result::Unavailable);
    transport.secure_transport = true;
    assert(dispatch() == Result::Unavailable);
    transport.trusted_utc = true;
    assert(dispatch() == Result::Index);
    puts("[PASS] Transport and trusted UTC gates");

    request.route = Route::Status;
    assert(dispatch() == Result::BadRequest);
    request.authenticated_header = true;
    assert(dispatch() == Result::Unauthorized);
    assert(fixture.status_calls == 0);
    puts("[PASS] Missing and invalid session tokens cannot access status");

    request.clear();
    request.route = Route::Login;
    request.body_size = MaxBodyBytes + 1;
    assert(dispatch() == Result::BadRequest);
    request.body_size = 1;
    request.body[0] = 41;
    assert(dispatch() == Result::Unauthorized);
    assert(fixture.random_calls == 0);
    request.body[0] = 42;
    assert(dispatch() == Result::LoginSuccess);
    assert(fixture.random_calls == 1);
    const auto token = response.token;
    assert(nonzero(token.bytes, sizeof(token.bytes)));
    puts("[PASS] Login rejects malformed and incorrect credentials before issuing token");

    request.clear();
    request.route = Route::Status;
    request.authenticated_header = true;
    request.token = token;
    assert(dispatch() == Result::Forbidden);
    assert(fixture.status_calls == 1);
    assert(!nonzero(response.token.bytes, sizeof(response.token.bytes)));
    fixture.permitted = true;
    assert(dispatch() == Result::StatusSuccess);
    assert(fixture.status_calls == 2);
    puts("[PASS] Authenticated session does not bypass independent status authorization");

    request.route = Route::Logout;
    assert(dispatch() == Result::LogoutSuccess);
    request.route = Route::Status;
    assert(dispatch() == Result::Unauthorized);
    assert(fixture.status_calls == 2);
    puts("[PASS] Logout revokes access immediately");

    request.route = static_cast<Route>(255);
    assert(dispatch() == Result::BadRequest);
    assert(fixture.status_calls == 2);
    assert(!nonzero(response.token.bytes, sizeof(response.token.bytes)));
    puts("[PASS] Unknown routes and stale response tokens rejected");
    request.clear();
    request.route = Route::Login;
    request.body_size = 1;
    request.body[0] = 42;
    transport.monotonic_ms = 100;
    assert(dispatch() == Result::LoginSuccess);
    const auto second_token = response.token;
    assert(auth.session_count() == 1);
    request.clear();
    request.route = Route::Index;
    transport.trusted_utc = false;
    transport.monotonic_ms = 101;
    assert(dispatch() == Result::Unavailable);
    assert(auth.session_count() == 0);
    transport.trusted_utc = true;
    transport.monotonic_ms = 102;
    request.route = Route::Status;
    request.authenticated_header = true;
    request.token = second_token;
    assert(dispatch() == Result::Unauthorized);
    assert(fixture.status_calls == 2);
    puts("[PASS] UTC loss on public route revokes existing sessions");

    request.clear();
    request.route = Route::Index;
    transport.monotonic_ms = 101;
    assert(dispatch() == Result::Unavailable);
    assert(!auth.configured());
    assert(!auth.configure(credential));
    transport.monotonic_ms = 103;
    assert(dispatch() == Result::Unavailable);
    puts("[PASS] Public routes cannot bypass shared clock rollback protection");
    puts("Web request dispatcher: PASS 8/8");
    return 0;
}
