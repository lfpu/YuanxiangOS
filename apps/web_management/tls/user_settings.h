#ifndef YUANXIANGOS_TLS_USER_SETTINGS_H
#define YUANXIANGOS_TLS_USER_SETTINGS_H

/* Phase 7.3 isolated freestanding TLS feasibility configuration.
 * Not a production deployment configuration. */
#define SINGLE_THREADED
#define WOLFSSL_USER_IO
#define WOLFSSL_NO_SOCK
#define NO_FILESYSTEM
#define NO_WRITEV
#define NO_DEV_RANDOM
#define WOLFSSL_NO_ASM
#define WOLFSSL_SMALL_STACK
#define USE_WOLF_STRCASECMP
#define USE_WOLF_STRNCASECMP
#define WOLFSSL_SP_MATH_ALL
#define WOLFSSL_SP_SMALL
#define WOLFSSL_HAVE_SP_ECC
#define WOLFSSL_SP_NO_ASM

#define WOLFSSL_TLS13
#define WOLFSSL_NO_TLS12
#define NO_OLD_TLS
#define NO_WOLFSSL_CLIENT
#define HAVE_ECC
#define ECC_TIMING_RESISTANT
#define HAVE_AESGCM
#define GCM_SMALL
#define HAVE_HKDF
#define HAVE_TLS_EXTENSIONS
#define HAVE_SUPPORTED_CURVES
#define NO_RSA
#define NO_DH
#define NO_DSA
#define NO_MD4
#define NO_MD5
#define NO_SHA
#define NO_RC4
#define NO_DES3
#define NO_PSK
#define NO_SESSION_CACHE
#define NO_WOLFSSL_DIR
#define NO_ERROR_STRINGS

/* Freestanding, locale-independent character operations. */
#define CTYPE_USER
#define XTOLOWER(c) yuanxiangos_tls_tolower((c))
#define XTOUPPER(c) yuanxiangos_tls_toupper((c))
#define XISALNUM(c) yuanxiangos_tls_isalnum((c))
#define XISASCII(c) yuanxiangos_tls_isascii((c))
#define XISSPACE(c) yuanxiangos_tls_isspace((c))

/* Retain certificate signature and validity checks. */
#define TIME_OVERRIDES
#define WOLFSSL_GMTIME
#define XTIME yuanxiangos_tls_time
#define XGMTIME yuanxiangos_tls_gmtime
#define NEED_TMP_TIME
#define CUSTOM_RAND_GENERATE_BLOCK yuanxiangos_tls_random

#ifdef __cplusplus
extern "C" {
#endif
int yuanxiangos_tls_random(unsigned char* output, unsigned int size);
int yuanxiangos_tls_tolower(int value);
int yuanxiangos_tls_toupper(int value);
int yuanxiangos_tls_isalnum(int value);
int yuanxiangos_tls_isascii(int value);
int yuanxiangos_tls_isspace(int value);
#ifdef __cplusplus
}
#endif

#endif
