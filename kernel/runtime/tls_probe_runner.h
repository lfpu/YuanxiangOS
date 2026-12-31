#ifndef GRAPHOS_TLS_PROBE_RUNNER_H
#define GRAPHOS_TLS_PROBE_RUNNER_H

#if defined(GRAPHOS_TLS_RUNTIME_PROBE)
namespace GraphOS::Runtime::TLSProbe {
void poll();
}
#endif

#endif
