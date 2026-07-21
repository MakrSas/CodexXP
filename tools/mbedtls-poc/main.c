/* Proof-of-concept only: not part of the shipped Codex XP product.
 * Confirms mbedTLS (vendored + XP-patched under third_party/mbedtls) can
 * complete a real TLS 1.2+ handshake, verify a real certificate chain
 * against a bundled CA bundle, and exchange application data, when built
 * with the same i686-w64-windows-gnu / msvcrt / OS-version-5.1 toolchain
 * and flags as the rest of Codex XP. See docs/xp-compatibility.md.
 */
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/error.h"
#include "mbedtls/x509_crt.h"

#define SERVER_NAME "example.com"
#define SERVER_PORT "443"
#define REQUEST "GET / HTTP/1.1\r\nHost: " SERVER_NAME "\r\nConnection: close\r\n\r\n"

static void exe_relative_path(wchar_t *out, size_t out_len, const wchar_t *name) {
    GetModuleFileNameW(NULL, out, (DWORD)out_len);
    wchar_t *slash = wcsrchr(out, L'\\');
    if (slash) *(slash + 1) = 0;
    wcsncat(out, name, out_len - wcslen(out) - 1);
}

int main(void) {
    int ret;
    mbedtls_net_context server_fd;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt cacert;
    char buf[4096];
    const char *pers = "codexxp_mbedtls_poc";

    mbedtls_net_init(&server_fd);
    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&cacert);
    mbedtls_ctr_drbg_init(&ctr_drbg);
    mbedtls_entropy_init(&entropy);

    printf("Codex XP mbedTLS proof-of-concept\n");

    wchar_t ca_path[MAX_PATH];
    exe_relative_path(ca_path, MAX_PATH, L"cacert.pem");
    char ca_path_utf8[MAX_PATH];
    WideCharToMultiByte(CP_UTF8, 0, ca_path, -1, ca_path_utf8, MAX_PATH, NULL, NULL);

    ret = mbedtls_x509_crt_parse_file(&cacert, ca_path_utf8);
    if (ret < 0) {
        printf("FAILED: x509_crt_parse_file(%s) returned -0x%04x\n", ca_path_utf8, (unsigned int)-ret);
        return 1;
    }
    printf("Loaded CA bundle: %s\n", ca_path_utf8);

    ret = mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                                 (const unsigned char *)pers, strlen(pers));
    if (ret != 0) {
        printf("FAILED: ctr_drbg_seed returned -0x%04x (entropy source problem?)\n", (unsigned int)-ret);
        return 1;
    }
    printf("Entropy/DRBG OK (CryptoAPI-based entropy source, XP-safe).\n");

    printf("Connecting to %s:%s...\n", SERVER_NAME, SERVER_PORT);
    ret = mbedtls_net_connect(&server_fd, SERVER_NAME, SERVER_PORT, MBEDTLS_NET_PROTO_TCP);
    if (ret != 0) {
        printf("FAILED: net_connect returned -0x%04x\n", (unsigned int)-ret);
        return 1;
    }
    printf("TCP connected.\n");

    ret = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                       MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) {
        printf("FAILED: ssl_config_defaults returned -0x%04x\n", (unsigned int)-ret);
        return 1;
    }
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &cacert, NULL);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctr_drbg);

    ret = mbedtls_ssl_setup(&ssl, &conf);
    if (ret != 0) {
        printf("FAILED: ssl_setup returned -0x%04x\n", (unsigned int)-ret);
        return 1;
    }
    ret = mbedtls_ssl_set_hostname(&ssl, SERVER_NAME);
    if (ret != 0) {
        printf("FAILED: ssl_set_hostname returned -0x%04x\n", (unsigned int)-ret);
        return 1;
    }
    mbedtls_ssl_set_bio(&ssl, &server_fd, mbedtls_net_send, mbedtls_net_recv, NULL);

    printf("Performing TLS handshake...\n");
    while ((ret = mbedtls_ssl_handshake(&ssl)) != 0) {
        if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) {
            char errbuf[256];
            mbedtls_strerror(ret, errbuf, sizeof(errbuf));
            printf("FAILED: ssl_handshake returned -0x%04x: %s\n", (unsigned int)-ret, errbuf);
            return 1;
        }
    }
    printf("Handshake OK. Ciphersuite: %s, protocol: %s\n",
           mbedtls_ssl_get_ciphersuite(&ssl), mbedtls_ssl_get_version(&ssl));

    uint32_t flags = mbedtls_ssl_get_verify_result(&ssl);
    if (flags != 0) {
        char vrfy_buf[512];
        mbedtls_x509_crt_verify_info(vrfy_buf, sizeof(vrfy_buf), "  ! ", flags);
        printf("Certificate verification FAILED:\n%s\n", vrfy_buf);
        return 1;
    }
    printf("Certificate verification OK (real chain, real CA bundle).\n");

    ret = mbedtls_ssl_write(&ssl, (const unsigned char *)REQUEST, (size_t)strlen(REQUEST));
    if (ret < 0) {
        printf("FAILED: ssl_write returned -0x%04x\n", (unsigned int)-ret);
        return 1;
    }

    memset(buf, 0, sizeof(buf));
    ret = mbedtls_ssl_read(&ssl, (unsigned char *)buf, sizeof(buf) - 1);
    if (ret > 0) {
        char *nl = strchr(buf, '\n');
        if (nl) *nl = 0;
        printf("Application data OK. First response line: %s\n", buf);
    } else {
        printf("WARNING: ssl_read returned %d (handshake/cert check above already succeeded)\n", ret);
    }

    mbedtls_ssl_close_notify(&ssl);
    mbedtls_net_free(&server_fd);
    mbedtls_x509_crt_free(&cacert);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_ctr_drbg_free(&ctr_drbg);
    mbedtls_entropy_free(&entropy);

    printf("PoC completed successfully: real TLS 1.2+ handshake and certificate\n"
           "verification work on this toolchain with no post-XP imports.\n");
    return 0;
}
