#ifndef YUANXIANGOS_RUNTIME_PROBE_H
#define YUANXIANGOS_RUNTIME_PROBE_H

namespace YuanxiangOS::Runtime::Probe {
// Explicit diagnostic boot option only; never launch test tasks by default.
void initialize();
void poll();
// True only after explicitly requested background diagnostics pass and reap.
bool passed();
}
#endif
