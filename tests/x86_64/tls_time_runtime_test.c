#include <assert.h>
#include <stddef.h>
/* Use wolfSSL's configured time types, not the host libc definitions. */
#include <stdio.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/asn.h>

extern int yuanxiangos_tls_time_ready(void);
extern time_t yuanxiangos_tls_time(time_t* output);
extern struct tm* yuanxiangos_tls_gmtime(const time_t* timer, struct tm* result);

int main(void) {
    struct tm result = {0};
    time_t stored = 0;
    time_t unavailable = yuanxiangos_tls_time(&stored);
    assert(!yuanxiangos_tls_time_ready());
    assert(unavailable < 0 && stored == unavailable);
    assert(yuanxiangos_tls_time(NULL) == unavailable);
    assert(yuanxiangos_tls_gmtime(&unavailable, &result) == NULL);
    assert(yuanxiangos_tls_gmtime(NULL, &result) == NULL);
    assert(yuanxiangos_tls_gmtime(&unavailable, NULL) == NULL);

    time_t shifted = unavailable + 86400;
    assert(yuanxiangos_tls_gmtime(&shifted, &result) == NULL);
    shifted = unavailable - 86400;
    assert(yuanxiangos_tls_gmtime(&shifted, &result) == NULL);
    time_t invalid = -1;
    assert(yuanxiangos_tls_gmtime(&invalid, &result) == NULL);
    invalid = 253402300800LL;
    assert(yuanxiangos_tls_gmtime(&invalid, &result) == NULL);

    time_t epoch = 0;
    assert(yuanxiangos_tls_gmtime(&epoch, &result) == &result);
    assert(result.tm_year == 70 && result.tm_mon == 0 && result.tm_mday == 1);
    epoch = 951782400LL;
    assert(yuanxiangos_tls_gmtime(&epoch, &result) == &result);
    assert(result.tm_year == 100 && result.tm_mon == 1 && result.tm_mday == 29);
    epoch = 253402300799LL;
    assert(yuanxiangos_tls_gmtime(&epoch, &result) == &result);
    assert(result.tm_year == 8099 && result.tm_mon == 11 && result.tm_mday == 31);
    assert(result.tm_hour == 23 && result.tm_min == 59 && result.tm_sec == 59);

    const byte before[] = "20200101000000Z";
    const byte after[] = "20300101000000Z";
    const byte offset[] = "20200101000000+0800";
    const byte utc[] = "200101000000Z";
    assert(wc_ValidateDate(before, ASN_GENERALIZED_TIME, ASN_BEFORE, sizeof(before)-1) == 0);
    assert(wc_ValidateDate(after, ASN_GENERALIZED_TIME, ASN_AFTER, sizeof(after)-1) == 0);
    assert(wc_ValidateDate(offset, ASN_GENERALIZED_TIME, ASN_BEFORE, sizeof(offset)-1) == 0);
    assert(wc_ValidateDate(offset, ASN_GENERALIZED_TIME, ASN_AFTER, sizeof(offset)-1) == 0);
    assert(wc_ValidateDate(utc, ASN_UTC_TIME, ASN_BEFORE, sizeof(utc)-1) == 0);
    assert(wc_ValidateDate(utc, ASN_UTC_TIME, ASN_AFTER, sizeof(utc)-1) == 0);

    /* Explicit synthetic time is used only to exercise the real validator.
     * It is never installed as the runtime clock or a trusted UTC source. */
    const time_t fixture = 1735689600LL;
    assert(wc_ValidateDateWithTime(before, ASN_GENERALIZED_TIME, ASN_BEFORE, fixture, sizeof(before)-1) == 1);
    assert(wc_ValidateDateWithTime(after, ASN_GENERALIZED_TIME, ASN_AFTER, fixture, sizeof(after)-1) == 1);
    assert(wc_ValidateDateWithTime(after, ASN_GENERALIZED_TIME, ASN_BEFORE, fixture, sizeof(after)-1) == 0);
    assert(wc_ValidateDateWithTime(before, ASN_GENERALIZED_TIME, ASN_AFTER, fixture, sizeof(before)-1) == 0);
    assert(!yuanxiangos_tls_time_ready());
    puts("TLS time runtime and real ASN.1 date validation: PASS");
    return 0;
}
