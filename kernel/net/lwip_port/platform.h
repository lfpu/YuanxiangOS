#ifndef GRAPHOS_LWIP_PLATFORM_H
#define GRAPHOS_LWIP_PLATFORM_H

/* Check hardware random-number availability before starting lwIP.
 * Failure leaves the network stack disabled rather than using a fixed seed.
 */
#include <stdint.h>

bool graphos_network_random_ready();
// Fill a bounded kernel-owned buffer. Failure wipes the entire buffer.
bool graphos_random_bytes(uint8_t* output, uint32_t bytes);

#endif
