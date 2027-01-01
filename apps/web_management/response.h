#ifndef YUANXIANGOS_WEB_RESPONSE_H
#define YUANXIANGOS_WEB_RESPONSE_H

#include "response_buffer.h"
#include "request_dispatch.h"

namespace YuanxiangOS::Web {

constexpr size_t ResponseBodyCapacity = 4096;
constexpr size_t WireResponseCapacity = 4608;
using BodyBuffer = ResponseBuffer<ResponseBodyCapacity>;
using WireBuffer = ResponseBuffer<WireResponseCapacity>;

// Status data must be produced by an independently authorized snapshot
// provider. Do not pass raw request data or untrusted HTML here.
bool encode_response(const RequestDispatcher::Response& response,
                     const BodyBuffer* authorized_status,
                     WireBuffer& output);

}
#endif
