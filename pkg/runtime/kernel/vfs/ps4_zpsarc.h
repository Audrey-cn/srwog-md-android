#ifndef PS4_ZPSARC_H
#define PS4_ZPSARC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Read-only seekable Zstd-19 virtual PSARC container ("PSRZ" v1).
 *
 * Exposes a synthesized uncompressed PSARC v1.4 byte image to guest callers
 * (TOC blocks have stored_size == uncompressed_size, bypassing SceFios2's slow
 * per-64KiB zlib inflate) while reading 1 MiB Zstd-19 chunks from disk through
 * a shared 16-slot LRU decompressed block cache.
 */

#define PS4_ZPSARC_MAGIC "PSRZ"
#define PS4_ZPSARC_VERSION 1u
#define PS4_ZPSARC_MAX_CHUNK_BYTES (4u << 20)
#define PS4_ZPSARC_MAX_TOC_BYTES (64u << 20)

typedef struct Ps4ZpsarcArchive Ps4ZpsarcArchive;

/* Opens (or returns a cached instance of) a host .zpsarc file. Returns NULL on error. */
Ps4ZpsarcArchive *ps4_zpsarc_open_host(const char *host_path);

/* Virtual uncompressed PSARC size reported by stat / fstat / lseek(SEEK_END). */
uint64_t ps4_zpsarc_virtual_size(const Ps4ZpsarcArchive *arc);

/* Thread-safe virtual byte read across synthesized TOC + Zstd-19 chunks. */
ssize_t ps4_zpsarc_pread(Ps4ZpsarcArchive *arc, void *buf, size_t count, off_t offset);

/* Tears down cached archives, LRU block buffers, and Zstd contexts on VFS shutdown. */
void ps4_zpsarc_destroy(void);

#ifdef __cplusplus
}
#endif

#endif /* PS4_ZPSARC_H */
