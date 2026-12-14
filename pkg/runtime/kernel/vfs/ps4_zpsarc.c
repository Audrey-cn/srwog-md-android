#include "ps4_zpsarc.h"

#include <zstd.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#define PS4Z_LOG(...) __android_log_print(ANDROID_LOG_INFO, "PS4ZSTD", __VA_ARGS__)
#else
#define PS4Z_LOG(...) fprintf(stderr, "[PS4ZSTD] " __VA_ARGS__), fprintf(stderr, "\n")
#endif

#pragma pack(push, 1)
typedef struct Ps4ZpsarcDiskHeader {
    uint8_t magic[4];
    uint32_t version;
    uint64_t virtual_size;
    uint32_t toc_size;
    uint32_t chunk_size;
    uint32_t num_chunks;
    uint32_t flags;
    uint64_t payload_uncomp_size;
} Ps4ZpsarcDiskHeader;

typedef struct Ps4ZpsarcChunkDesc {
    uint64_t file_offset;
    uint32_t comp_size;
    uint32_t uncomp_size;
} Ps4ZpsarcChunkDesc;
#pragma pack(pop)

_Static_assert(sizeof(Ps4ZpsarcDiskHeader) == 40, "Ps4ZpsarcDiskHeader size");
_Static_assert(sizeof(Ps4ZpsarcChunkDesc) == 16, "Ps4ZpsarcChunkDesc size");

struct Ps4ZpsarcArchive {
    uint32_t id;
    int fd;
    uint64_t virtual_size;
    uint64_t payload_size;
    uint32_t toc_size;
    uint32_t chunk_size;
    uint32_t num_chunks;
    uint8_t *toc_bytes;
    Ps4ZpsarcChunkDesc *chunks;
    char host_path[PATH_MAX];
};

#define MAX_ZPSARC_ARCHIVES 32
#define ZPSARC_CACHE_SLOTS 16
#define ZPSARC_DCTX_SLOTS 4

typedef struct ZpsarcCacheSlot {
    uint32_t archive_id;
    uint32_t chunk_idx;
    uint64_t stamp;
    uint32_t valid_len;
    uint32_t cap;
    uint8_t *data;
    int occupied;
} ZpsarcCacheSlot;

static Ps4ZpsarcArchive *g_archives[MAX_ZPSARC_ARCHIVES];
static uint32_t g_archive_count = 0;
static pthread_mutex_t g_arc_mutex = PTHREAD_MUTEX_INITIALIZER;

static ZpsarcCacheSlot g_cache[ZPSARC_CACHE_SLOTS];
static uint64_t g_cache_clock = 0;
static pthread_mutex_t g_cache_mutex = PTHREAD_MUTEX_INITIALIZER;

static ZSTD_DCtx *g_dctxs[ZPSARC_DCTX_SLOTS];
static int g_dctx_busy[ZPSARC_DCTX_SLOTS];
static pthread_mutex_t g_dctx_mutex = PTHREAD_MUTEX_INITIALIZER;

static int pread_exact(int fd, void *buf, size_t len, off_t off) {
    uint8_t *dst = (uint8_t *)buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = pread(fd, dst + got, len - got, off + (off_t)got);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) {
            errno = EIO;
            return -1;
        }
        got += (size_t)n;
    }
    return 0;
}

static ZSTD_DCtx *acquire_dctx(int *out_slot) {
    pthread_mutex_lock(&g_dctx_mutex);
    for (int i = 0; i < ZPSARC_DCTX_SLOTS; i++) {
        if (!g_dctx_busy[i]) {
            if (!g_dctxs[i]) g_dctxs[i] = ZSTD_createDCtx();
            if (g_dctxs[i]) {
                g_dctx_busy[i] = 1;
                *out_slot = i;
                pthread_mutex_unlock(&g_dctx_mutex);
                return g_dctxs[i];
            }
        }
    }
    pthread_mutex_unlock(&g_dctx_mutex);
    *out_slot = -1;
    return ZSTD_createDCtx();
}

static void release_dctx(ZSTD_DCtx *dctx, int slot) {
    if (!dctx) return;
    if (slot >= 0 && slot < ZPSARC_DCTX_SLOTS) {
        pthread_mutex_lock(&g_dctx_mutex);
        g_dctx_busy[slot] = 0;
        pthread_mutex_unlock(&g_dctx_mutex);
        return;
    }
    ZSTD_freeDCtx(dctx);
}

static int validate_header(const Ps4ZpsarcDiskHeader *h, uint64_t disk_size) {
    if (memcmp(h->magic, PS4_ZPSARC_MAGIC, 4) != 0 || h->version != PS4_ZPSARC_VERSION) {
        return 0;
    }
    if (h->toc_size == 0 || h->toc_size > PS4_ZPSARC_MAX_TOC_BYTES) return 0;
    if (h->chunk_size < 4096u || h->chunk_size > PS4_ZPSARC_MAX_CHUNK_BYTES) return 0;
    if (h->virtual_size != (uint64_t)h->toc_size + h->payload_uncomp_size) return 0;
    uint64_t table_off = sizeof(Ps4ZpsarcDiskHeader) + (uint64_t)h->toc_size;
    uint64_t table_bytes = (uint64_t)h->num_chunks * sizeof(Ps4ZpsarcChunkDesc);
    if (table_off + table_bytes > disk_size) return 0;
    return 1;
}

Ps4ZpsarcArchive *ps4_zpsarc_open_host(const char *host_path) {
    if (!host_path || !*host_path) {
        errno = EINVAL;
        return NULL;
    }

    pthread_mutex_lock(&g_arc_mutex);
    for (uint32_t i = 0; i < g_archive_count; i++) {
        if (g_archives[i] && strcmp(g_archives[i]->host_path, host_path) == 0) {
            Ps4ZpsarcArchive *cached = g_archives[i];
            pthread_mutex_unlock(&g_arc_mutex);
            return cached;
        }
    }
    if (g_archive_count >= MAX_ZPSARC_ARCHIVES) {
        pthread_mutex_unlock(&g_arc_mutex);
        errno = ENFILE;
        return NULL;
    }
    pthread_mutex_unlock(&g_arc_mutex);

    int fd = open(host_path, O_RDONLY);
    if (fd < 0) return NULL;

    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
        (uint64_t)st.st_size < sizeof(Ps4ZpsarcDiskHeader)) {
        close(fd);
        errno = EINVAL;
        return NULL;
    }

    Ps4ZpsarcDiskHeader hdr;
    if (pread_exact(fd, &hdr, sizeof(hdr), 0) != 0 ||
        !validate_header(&hdr, (uint64_t)st.st_size)) {
        close(fd);
        errno = EINVAL;
        return NULL;
    }

    uint8_t *toc_bytes = (uint8_t *)malloc(hdr.toc_size);
    size_t desc_bytes = (size_t)hdr.num_chunks * sizeof(Ps4ZpsarcChunkDesc);
    Ps4ZpsarcChunkDesc *chunks = desc_bytes ? (Ps4ZpsarcChunkDesc *)malloc(desc_bytes) : NULL;
    Ps4ZpsarcArchive *arc = (Ps4ZpsarcArchive *)calloc(1, sizeof(Ps4ZpsarcArchive));
    if (!toc_bytes || (desc_bytes && !chunks) || !arc) {
        free(toc_bytes);
        free(chunks);
        free(arc);
        close(fd);
        errno = ENOMEM;
        return NULL;
    }

    off_t toc_off = (off_t)sizeof(Ps4ZpsarcDiskHeader);
    off_t tbl_off = toc_off + (off_t)hdr.toc_size;
    if (pread_exact(fd, toc_bytes, hdr.toc_size, toc_off) != 0 ||
        (desc_bytes && pread_exact(fd, chunks, desc_bytes, tbl_off) != 0)) {
        free(toc_bytes);
        free(chunks);
        free(arc);
        close(fd);
        errno = EIO;
        return NULL;
    }

    uint64_t expected_uncomp = 0;
    for (uint32_t i = 0; i < hdr.num_chunks; i++) {
        if (chunks[i].uncomp_size == 0 || chunks[i].uncomp_size > hdr.chunk_size ||
            chunks[i].comp_size == 0 || chunks[i].comp_size > chunks[i].uncomp_size ||
            chunks[i].file_offset + chunks[i].comp_size > (uint64_t)st.st_size) {
            free(toc_bytes);
            free(chunks);
            free(arc);
            close(fd);
            errno = EINVAL;
            return NULL;
        }
        expected_uncomp += chunks[i].uncomp_size;
    }
    if (expected_uncomp != hdr.payload_uncomp_size) {
        free(toc_bytes);
        free(chunks);
        free(arc);
        close(fd);
        errno = EINVAL;
        return NULL;
    }

    arc->fd = fd;
    arc->virtual_size = hdr.virtual_size;
    arc->payload_size = hdr.payload_uncomp_size;
    arc->toc_size = hdr.toc_size;
    arc->chunk_size = hdr.chunk_size;
    arc->num_chunks = hdr.num_chunks;
    arc->toc_bytes = toc_bytes;
    arc->chunks = chunks;
    strncpy(arc->host_path, host_path, sizeof(arc->host_path) - 1);
    arc->host_path[sizeof(arc->host_path) - 1] = '\0';

    pthread_mutex_lock(&g_arc_mutex);
    for (uint32_t i = 0; i < g_archive_count; i++) {
        if (g_archives[i] && strcmp(g_archives[i]->host_path, host_path) == 0) {
            Ps4ZpsarcArchive *existing = g_archives[i];
            pthread_mutex_unlock(&g_arc_mutex);
            free(toc_bytes);
            free(chunks);
            free(arc);
            close(fd);
            return existing;
        }
    }
    if (g_archive_count >= MAX_ZPSARC_ARCHIVES) {
        pthread_mutex_unlock(&g_arc_mutex);
        free(toc_bytes);
        free(chunks);
        free(arc);
        close(fd);
        errno = ENFILE;
        return NULL;
    }
    arc->id = g_archive_count + 1u;
    g_archives[g_archive_count++] = arc;
    pthread_mutex_unlock(&g_arc_mutex);

    PS4Z_LOG("mounted %s (disk=%.2f MiB, virtual=%.2f MiB, chunks=%u x %u KiB)",
             host_path, (double)st.st_size / 1048576.0,
             (double)arc->virtual_size / 1048576.0, arc->num_chunks, arc->chunk_size / 1024u);
    return arc;
}

uint64_t ps4_zpsarc_virtual_size(const Ps4ZpsarcArchive *arc) {
    return arc ? arc->virtual_size : 0u;
}

static int cache_copy_hit(uint32_t arc_id, uint32_t chunk_idx, uint32_t in_off,
                          void *dst, size_t take) {
    pthread_mutex_lock(&g_cache_mutex);
    for (int i = 0; i < ZPSARC_CACHE_SLOTS; i++) {
        ZpsarcCacheSlot *s = &g_cache[i];
        if (s->occupied && s->archive_id == arc_id && s->chunk_idx == chunk_idx) {
            if ((uint64_t)in_off + take > s->valid_len) {
                pthread_mutex_unlock(&g_cache_mutex);
                errno = EIO;
                return -1;
            }
            memcpy(dst, s->data + in_off, take);
            s->stamp = ++g_cache_clock;
            pthread_mutex_unlock(&g_cache_mutex);
            return 1;
        }
    }
    pthread_mutex_unlock(&g_cache_mutex);
    return 0;
}

static int decompress_chunk_to_buf(const Ps4ZpsarcArchive *arc, uint32_t chunk_idx,
                                   uint8_t **out_buf, uint32_t *out_len) {
    const Ps4ZpsarcChunkDesc *cd = &arc->chunks[chunk_idx];
    uint8_t *dec = (uint8_t *)malloc(cd->uncomp_size);
    if (!dec) {
        errno = ENOMEM;
        return -1;
    }
    if (cd->comp_size == cd->uncomp_size) {
        if (pread_exact(arc->fd, dec, cd->uncomp_size, (off_t)cd->file_offset) != 0) {
            free(dec);
            errno = EIO;
            return -1;
        }
        *out_buf = dec;
        *out_len = cd->uncomp_size;
        return 0;
    }

    uint8_t *comp = (uint8_t *)malloc(cd->comp_size);
    if (!comp) {
        free(dec);
        errno = ENOMEM;
        return -1;
    }
    if (pread_exact(arc->fd, comp, cd->comp_size, (off_t)cd->file_offset) != 0) {
        free(comp);
        free(dec);
        errno = EIO;
        return -1;
    }

    int dslot = -1;
    ZSTD_DCtx *dctx = acquire_dctx(&dslot);
    if (!dctx) {
        free(comp);
        free(dec);
        errno = ENOMEM;
        return -1;
    }
    size_t zres = ZSTD_decompressDCtx(dctx, dec, cd->uncomp_size, comp, cd->comp_size);
    release_dctx(dctx, dslot);
    free(comp);

    if (ZSTD_isError(zres) || zres != cd->uncomp_size) {
        PS4Z_LOG("decompress error %s chunk=%u: %s", arc->host_path, chunk_idx,
                 ZSTD_isError(zres) ? ZSTD_getErrorName(zres) : "size mismatch");
        free(dec);
        errno = EIO;
        return -1;
    }
    *out_buf = dec;
    *out_len = cd->uncomp_size;
    return 0;
}

static void cache_install_and_copy(uint32_t arc_id, uint32_t chunk_idx,
                                   uint8_t *fresh_buf, uint32_t len,
                                   uint32_t in_off, void *dst, size_t take) {
    memcpy(dst, fresh_buf + in_off, take);

    pthread_mutex_lock(&g_cache_mutex);
    int victim = 0;
    uint64_t oldest = UINT64_MAX;
    for (int i = 0; i < ZPSARC_CACHE_SLOTS; i++) {
        ZpsarcCacheSlot *s = &g_cache[i];
        if (s->occupied && s->archive_id == arc_id && s->chunk_idx == chunk_idx) {
            pthread_mutex_unlock(&g_cache_mutex);
            free(fresh_buf);
            return;
        }
        if (!s->occupied) {
            victim = i;
            break;
        }
        if (s->stamp < oldest) {
            oldest = s->stamp;
            victim = i;
        }
    }
    ZpsarcCacheSlot *slot = &g_cache[victim];
    free(slot->data);
    slot->data = fresh_buf;
    slot->cap = len;
    slot->valid_len = len;
    slot->archive_id = arc_id;
    slot->chunk_idx = chunk_idx;
    slot->stamp = ++g_cache_clock;
    slot->occupied = 1;
    pthread_mutex_unlock(&g_cache_mutex);
}

ssize_t ps4_zpsarc_pread(Ps4ZpsarcArchive *arc, void *buf, size_t count, off_t offset) {
    if (!arc || !buf) {
        errno = EFAULT;
        return -1;
    }
    if (offset < 0) {
        errno = EINVAL;
        return -1;
    }
    uint64_t pos = (uint64_t)offset;
    if (pos >= arc->virtual_size || count == 0) {
        return 0;
    }
    size_t remain = count;
    if (pos + remain > arc->virtual_size) {
        remain = (size_t)(arc->virtual_size - pos);
    }

    uint8_t *dst = (uint8_t *)buf;
    size_t done = 0;

    if (pos < arc->toc_size) {
        size_t toc_take = arc->toc_size - (size_t)pos;
        if (toc_take > remain) toc_take = remain;
        memcpy(dst, arc->toc_bytes + pos, toc_take);
        dst += toc_take;
        pos += toc_take;
        done += toc_take;
        remain -= toc_take;
    }

    while (remain > 0) {
        uint64_t payload_pos = pos - arc->toc_size;
        uint32_t chunk_idx = (uint32_t)(payload_pos / arc->chunk_size);
        uint32_t in_off = (uint32_t)(payload_pos % arc->chunk_size);
        if (chunk_idx >= arc->num_chunks) break;

        uint32_t avail_in_chunk = arc->chunks[chunk_idx].uncomp_size - in_off;
        size_t take = remain < avail_in_chunk ? remain : avail_in_chunk;

        int hit = cache_copy_hit(arc->id, chunk_idx, in_off, dst, take);
        if (hit < 0) return done > 0 ? (ssize_t)done : -1;
        if (hit == 0) {
            uint8_t *dec = NULL;
            uint32_t dec_len = 0;
            if (decompress_chunk_to_buf(arc, chunk_idx, &dec, &dec_len) != 0) {
                return done > 0 ? (ssize_t)done : -1;
            }
            cache_install_and_copy(arc->id, chunk_idx, dec, dec_len, in_off, dst, take);
        }

        dst += take;
        pos += take;
        done += take;
        remain -= take;
    }
    return (ssize_t)done;
}

void ps4_zpsarc_destroy(void) {
    pthread_mutex_lock(&g_cache_mutex);
    for (int i = 0; i < ZPSARC_CACHE_SLOTS; i++) {
        free(g_cache[i].data);
        memset(&g_cache[i], 0, sizeof(g_cache[i]));
    }
    g_cache_clock = 0;
    pthread_mutex_unlock(&g_cache_mutex);

    pthread_mutex_lock(&g_dctx_mutex);
    for (int i = 0; i < ZPSARC_DCTX_SLOTS; i++) {
        if (g_dctxs[i]) ZSTD_freeDCtx(g_dctxs[i]);
        g_dctxs[i] = NULL;
        g_dctx_busy[i] = 0;
    }
    pthread_mutex_unlock(&g_dctx_mutex);

    pthread_mutex_lock(&g_arc_mutex);
    for (uint32_t i = 0; i < g_archive_count; i++) {
        Ps4ZpsarcArchive *arc = g_archives[i];
        if (!arc) continue;
        if (arc->fd >= 0) close(arc->fd);
        free(arc->toc_bytes);
        free(arc->chunks);
        free(arc);
        g_archives[i] = NULL;
    }
    g_archive_count = 0;
    pthread_mutex_unlock(&g_arc_mutex);
}
