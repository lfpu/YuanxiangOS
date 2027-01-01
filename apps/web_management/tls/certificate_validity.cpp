#include "certificate_validity.h"
#include <yuanxiangos/web_configuration.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/asn.h>
#include <wolfssl/wolfcrypt/asn_public.h>
#include "../../../kernel/platform/utc_calendar.h"

namespace YuanxiangOS::Web::TLS {
namespace {

bool decode_date(const byte* encoded, int size, uint64_t& output) {
    output = 0;
    if (!encoded || size <= 0 || size > 32) return false;
    const byte* date = nullptr;
    byte format = 0;
    int length = 0;
    if (wc_GetDateInfo(encoded, size, &date, &format, &length) != 0 || !date)
        return false;
    // Restrict X.509 validity to canonical UTC encodings including seconds.
    if ((format == ASN_UTC_TIME && length != 13) ||
        (format == ASN_GENERALIZED_TIME && length != 15) ||
        (format != ASN_UTC_TIME && format != ASN_GENERALIZED_TIME)) return false;
    for (int i = 0; i < length - 1; ++i)
        if (date[i] < '0' || date[i] > '9') return false;
    if (date[length - 1] != 'Z') return false;
    struct tm calendar{};
    if (wc_GetDateAsCalendarTime(date, length, format, &calendar) != 0) return false;
    if (calendar.tm_year < 70 || calendar.tm_year > 8099 ||
        calendar.tm_mon < 0 || calendar.tm_mon > 11 ||
        calendar.tm_mday < 1 || calendar.tm_mday > 31 ||
        calendar.tm_hour < 0 || calendar.tm_hour > 23 ||
        calendar.tm_min < 0 || calendar.tm_min > 59 ||
        calendar.tm_sec < 0 || calendar.tm_sec > 59) return false;
    const Platform::UtcCalendar::DateTime value{
        static_cast<uint32_t>(calendar.tm_year + 1900),
        static_cast<uint8_t>(calendar.tm_mon + 1),
        static_cast<uint8_t>(calendar.tm_mday),
        static_cast<uint8_t>(calendar.tm_hour),
        static_cast<uint8_t>(calendar.tm_min),
        static_cast<uint8_t>(calendar.tm_sec)};
    return Platform::UtcCalendar::to_epoch(value, output);
}

}

bool read_certificate_validity(const uint8_t* der, uint32_t bytes,
                               CertificateValidity& output) {
    output = {};
    if (!der || !bytes || bytes > WebConfiguration::CertificateCapacity) return false;
    DecodedCert certificate{};
    wc_InitDecodedCert(&certificate, der, bytes, nullptr);
    CertificateValidity candidate{};
    // Parse only to extract dates. No certificate trust decision is made here.
    const bool valid = wc_ParseCert(&certificate, CERT_TYPE, NO_VERIFY, nullptr) == 0 &&
        decode_date(certificate.beforeDate, certificate.beforeDateLen, candidate.not_before) &&
        decode_date(certificate.afterDate, certificate.afterDateLen, candidate.not_after) &&
        candidate.not_before != 0 && candidate.not_after > candidate.not_before;
    wc_FreeDecodedCert(&certificate);
    if (!valid) return false;
    output = candidate;
    return true;
}

}
