// ps4_sha1.h - portable SHA-1 for the Android builds.
//
// The runtime's NID resolver (modules/libkernel/ps4_sysmodule.c) hashes "name || suffix"
// with SHA-1; macOS gets this from CommonCrypto, Android has no such framework. This is a
// small, dependency-free implementation of FIPS 180-4 SHA-1 (public-domain algorithm),
// exposing an API shaped like CommonCrypto so the call sites differ only in the prefix.
//
// Not a general-purpose crypto library: SHA-1 is used here only because it is the console's
// NID scheme, never for security.
#ifndef PS4_SHA1_H
#define PS4_SHA1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PS4_SHA1_DIGEST_LENGTH 20

typedef struct {
    uint32_t state[5];
    uint64_t bit_count;
    uint8_t buffer[64];
} PS4_SHA1_CTX;

void PS4_SHA1_Init(PS4_SHA1_CTX *ctx);
void PS4_SHA1_Update(PS4_SHA1_CTX *ctx, const void *data, size_t len);
// Writes the 20-byte digest to out and clears the context.
void PS4_SHA1_Final(uint8_t out[PS4_SHA1_DIGEST_LENGTH], PS4_SHA1_CTX *ctx);

#ifdef __cplusplus
}
#endif

#endif // PS4_SHA1_H
