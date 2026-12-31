#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/wc_port.h>
#include <stddef.h>
#include <limits.h>

/* Isolated TLS feasibility build. No trusted UTC provider is installed.
 * Do not substitute RTC data, monotonic ticks, or a fixed calendar date. */
_Static_assert(sizeof(time_t) == 8, "TLS requires 64-bit time_t");
_Static_assert((time_t)-1 < 0, "TLS requires signed time_t");

/* A sufficiently negative sentinel stays invalid even after ASN.1
 * timezone adjustments. Avoid TIME_MIN to leave arithmetic headroom. */
#define GRAPHOS_TLS_TIME_UNAVAILABLE ((time_t)-4611686018427387904LL)
#define GRAPHOS_TLS_MAX_EPOCH ((time_t)253402300799LL)

extern struct tm* gmtime_r(const time_t* timer, struct tm* result);

#if defined(GRAPHOS_WEB_MANAGEMENT_FIXTURE)
#include <stdint.h>
extern _Bool graphos_web_fixture_time(uint64_t* epoch, uint64_t* monotonic_ms);
#endif

int graphos_tls_time_ready(void) {
#if defined(GRAPHOS_WEB_MANAGEMENT_FIXTURE)
    uint64_t epoch = 0, monotonic_ms = 0;
    return graphos_web_fixture_time(&epoch, &monotonic_ms);
#else
    return 0;
#endif
}

time_t graphos_tls_time(time_t* output) {
    time_t value = GRAPHOS_TLS_TIME_UNAVAILABLE;
#if defined(GRAPHOS_WEB_MANAGEMENT_FIXTURE)
    uint64_t epoch = 0, monotonic_ms = 0;
    if (graphos_web_fixture_time(&epoch, &monotonic_ms) &&
        epoch > 0 && epoch <= GRAPHOS_TLS_MAX_EPOCH)
        value = (time_t)epoch;
#endif
    if (output != NULL) *output = value;
    return value;
}

struct tm* graphos_tls_gmtime(const time_t* timer, struct tm* result) {
    if (timer == NULL || result == NULL) return NULL;
    if (*timer < 0 || *timer > GRAPHOS_TLS_MAX_EPOCH) return NULL;
    /* Never pass an invalid time into wolfSSL's year-iteration loop. */
    result->tm_gmtoff = 0;
    result->tm_zone = NULL;
    return gmtime_r(timer, result);
}
