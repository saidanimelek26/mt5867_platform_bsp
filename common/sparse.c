#include "sparse.h"
#include "mmc.h"
#include "libc.h"
#include "mt5867_drivers.h"

#define CHUNK_TYPE_RAW       0xCAC1U
#define CHUNK_TYPE_FILL      0xCAC2U
#define CHUNK_TYPE_DONT_CARE 0xCAC3U
#define CHUNK_TYPE_CRC32     0xCAC4U

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t major_version;
    uint16_t minor_version;
    uint16_t file_hdr_sz;
    uint16_t chunk_hdr_sz;
    uint32_t blk_sz;
    uint32_t total_blks;
    uint32_t total_chunks;
    uint32_t image_checksum;
} sparse_hdr_t;

typedef struct __attribute__((packed)) {
    uint16_t chunk_type;
    uint16_t reserved;
    uint32_t chunk_sz;
    uint32_t total_sz;
} chunk_hdr_t;

int sparse_inspect(uint32_t src_addr)
{
    const sparse_hdr_t *h = (const sparse_hdr_t *)(uintptr_t)src_addr;

    if (h->magic != SPARSE_HEADER_MAGIC) {
        kprintf("No sparse magic at 0x%08x\n", src_addr);
        return -1;
    }
    kprintf("Sparse v%u.%u @ 0x%08x blk_sz=%u blks=%u chunks=%u\n",
            (uint32_t)h->major_version, (uint32_t)h->minor_version,
            src_addr, h->blk_sz, h->total_blks, h->total_chunks);
    return 0;
}

int sparse_unpack_ram(uint32_t src_addr, uint32_t dst_addr, uint32_t dst_max, uint32_t *out_bytes)
{
    const sparse_hdr_t *h = (const sparse_hdr_t *)(uintptr_t)src_addr;
    const uint8_t *p;
    uint32_t i, out_pos = 0U;

    if (h->magic != SPARSE_HEADER_MAGIC || h->blk_sz == 0U) {
        return -1;
    }
    p = (const uint8_t *)(uintptr_t)(src_addr + h->file_hdr_sz);

    for (i = 0U; i < h->total_chunks; ++i) {
        const chunk_hdr_t *ch = (const chunk_hdr_t *)p;
        const uint8_t *data = p + h->chunk_hdr_sz;
        uint32_t chunk_bytes = ch->chunk_sz * h->blk_sz;

        if (ch->chunk_type == CHUNK_TYPE_RAW) {
            if (out_pos + chunk_bytes > dst_max) return -2;
            memcpy((void *)(uintptr_t)(dst_addr + out_pos), data, chunk_bytes);
            out_pos += chunk_bytes;
        } else if (ch->chunk_type == CHUNK_TYPE_FILL) {
            uint32_t fill = *(const uint32_t *)data;
            uint32_t *d = (uint32_t *)(uintptr_t)(dst_addr + out_pos);
            uint32_t w, words = chunk_bytes >> 2;
            if (out_pos + chunk_bytes > dst_max) return -2;
            for (w = 0U; w < words; ++w) {
                d[w] = fill;
            }
            out_pos += chunk_bytes;
        } else if (ch->chunk_type == CHUNK_TYPE_DONT_CARE) {
            if (out_pos + chunk_bytes > dst_max) return -2;
            memset((void *)(uintptr_t)(dst_addr + out_pos), 0, chunk_bytes);
            out_pos += chunk_bytes;
        } else if (ch->chunk_type == CHUNK_TYPE_CRC32) {
            uint32_t expected = *(const uint32_t *)data;
            uint32_t calc = crc32_calc(0U, (const void *)(uintptr_t)dst_addr, out_pos);
            if (expected != 0U && calc != expected) {
                return -3;
            }
        } else {
            return -4;
        }
        p += ch->total_sz;
    }
    if (out_bytes) *out_bytes = out_pos;
    return 0;
}

int sparse_write_mmc(uint32_t src_addr, uint32_t start_lba, uint32_t max_lbas, uint32_t *out_bytes)
{
    const sparse_hdr_t *h = (const sparse_hdr_t *)(uintptr_t)src_addr;
    const uint8_t *p;
    uint32_t i, cur_lba = start_lba, total_written = 0U;
    uint8_t sec[512];

    if (h->magic != SPARSE_HEADER_MAGIC || (h->blk_sz & 511U) != 0U) {
        return -1;
    }
    p = (const uint8_t *)(uintptr_t)(src_addr + h->file_hdr_sz);

    for (i = 0U; i < h->total_chunks; ++i) {
        const chunk_hdr_t *ch = (const chunk_hdr_t *)p;
        const uint8_t *data = p + h->chunk_hdr_sz;
        uint32_t chunk_bytes = ch->chunk_sz * h->blk_sz;
        uint32_t secs = chunk_bytes >> 9;

        if ((cur_lba - start_lba) + secs > max_lbas) {
            return -2;
        }
        if (ch->chunk_type == CHUNK_TYPE_RAW) {
            if (mmc_write(cur_lba, secs, data) != 0) return -3;
            cur_lba += secs;
            total_written += chunk_bytes;
        } else if (ch->chunk_type == CHUNK_TYPE_FILL) {
            uint32_t fill = *(const uint32_t *)data;
            uint32_t *wsec = (uint32_t *)sec;
            uint32_t s, w;
            for (w = 0U; w < 128U; ++w) wsec[w] = fill;
            for (s = 0U; s < secs; ++s) {
                if (mmc_write(cur_lba + s, 1U, sec) != 0) return -3;
            }
            cur_lba += secs;
            total_written += chunk_bytes;
        } else if (ch->chunk_type == CHUNK_TYPE_DONT_CARE) {
            cur_lba += secs;
            total_written += chunk_bytes;
        } else if (ch->chunk_type != CHUNK_TYPE_CRC32) {
            return -4;
        }
        p += ch->total_sz;
    }
    if (out_bytes) *out_bytes = total_written;
    return 0;
}
