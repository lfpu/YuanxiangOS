#ifndef GRAPHOS_SERIAL_MANAGEMENT_H
#define GRAPHOS_SERIAL_MANAGEMENT_H

namespace GraphOS::Services::SerialManagement {

// Explicit trusted boot policy; disabled by default.
void initialize();
bool enabled();

// Bounded polling from the kernel main context only.
void poll();

}
#endif
