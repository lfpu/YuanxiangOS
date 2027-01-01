#include "response.h"
#include "management_page.h"

namespace YuanxiangOS::Web {

bool encode_response(const RequestDispatcher::Response& response,
                     const BodyBuffer* authorized_status,
                     WireBuffer& output) {
    using Result = RequestDispatcher::Result;
    output.clear();
    ResponseBuffer<256> body;
    const char* payload = nullptr;
    size_t payload_size = 0;
    const char* status = nullptr;
    const char* content_type = "application/json";

    switch (response.result) {
        case Result::Index:
            status = "200 OK";
            content_type = "text/html; charset=utf-8";
            payload_size = sizeof(ManagementPageStart) + sizeof(ManagementScript) +
                           sizeof(ManagementPageEnd) - 3;
            break;
        case Result::LoginSuccess:
            if (!nonzero(response.token.bytes, sizeof(response.token.bytes))) return false;
            status = "200 OK";
            if (!body.append("{\"token\":\"") ||
                !body.hex(response.token.bytes, sizeof(response.token.bytes)) ||
                !body.append("\"}\n")) return false;
            break;
        case Result::ConfirmationSuccess:
            status = "200 OK";
            if (!body.append("{\"result\":\"confirmed\"}\n")) return false;
            break;
        case Result::LogoutSuccess:
            status = "200 OK";
            if (!body.append("{\"result\":\"logged_out\"}\n")) return false;
            break;
        case Result::StatusSuccess:
            if (!authorized_status || !authorized_status->valid() || !authorized_status->size()) return false;
            status = "200 OK";
            payload = authorized_status->data();
            payload_size = authorized_status->size();
            break;
        case Result::BadRequest:
            status = "400 Bad Request";
            if (!body.append("{\"error\":\"bad_request\"}\n")) return false;
            break;
        case Result::Unauthorized:
            status = "401 Unauthorized";
            if (!body.append("{\"error\":\"unauthorized\"}\n")) return false;
            break;
        case Result::Forbidden:
            status = "403 Forbidden";
            if (!body.append("{\"error\":\"forbidden\"}\n")) return false;
            break;
        case Result::RateLimited:
            status = "429 Too Many Requests";
            if (!body.append("{\"error\":\"rate_limited\"}\n")) return false;
            break;
        case Result::Unavailable:
            status = "503 Service Unavailable";
            if (!body.append("{\"error\":\"unavailable\"}\n")) return false;
            break;
        default: return false;
    }
    const bool index = response.result == Result::Index;
    if (!payload && !index) {
        payload = body.data();
        payload_size = body.size();
    }
    const bool ok = output.append("HTTP/1.1 ") && output.append(status) &&
        output.append("\r\nContent-Type: ") && output.append(content_type) &&
        output.append("\r\nConnection: close\r\nCache-Control: no-store, private\r\n") &&
        output.append("Pragma: no-cache\r\nX-Content-Type-Options: nosniff\r\n") &&
        output.append("X-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n") &&
        output.append("Content-Security-Policy: ") &&
        output.append(index ? ManagementPageCsp : "default-src 'none'; frame-ancestors 'none'") &&
        output.append("\r\n") &&
        (response.result != Result::Unauthorized || output.append("WWW-Authenticate: Bearer\r\n")) &&
        output.append("Content-Length: ") && output.decimal(payload_size) &&
        output.append("\r\n\r\n") &&
        (index ? (output.append(ManagementPageStart, sizeof(ManagementPageStart) - 1) &&
                  output.append(ManagementScript, sizeof(ManagementScript) - 1) &&
                  output.append(ManagementPageEnd, sizeof(ManagementPageEnd) - 1))
               : output.append(payload, payload_size));
    if (!ok) output.clear();
    return ok;
}

}
