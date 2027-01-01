#ifndef YUANXIANGOS_TLS_CERTIFICATE_VALIDITY_H
#define YUANXIANGOS_TLS_CERTIFICATE_VALIDITY_H

#include <stdint.h>

namespace YuanxiangOS::Web::TLS {

// UTC must originate from an independently authorized time provider.
// This checks certificate validity dates, not certificate-chain trust.
struct CertificateValidity {
    uint64_t not_before = 0;
    uint64_t not_after = 0;

    bool permits(bool trusted_utc, uint64_t epoch) const {
        return trusted_utc && not_before != 0 &&
               not_after > not_before &&
               epoch >= not_before && epoch <= not_after;
    }
};

bool read_certificate_validity(const uint8_t* der, uint32_t bytes,
                               CertificateValidity& output);

}
#endif
