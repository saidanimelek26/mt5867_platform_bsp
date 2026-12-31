#include "lz4.h"
#include "libc.h"

#define LZ4_FRAME_MAGIC 0x184D2204UL

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int lz4_decompress_block(const uint8_t *src, size_t src_len,
                         uint8_t *dst, size_t dst_cap)
{
    size_t sp = 0U;
    size_t dp = 0U;

    if (!src || !dst) {
        return -1;
    }

    while (sp < src_len) {
        uint8_t tok = src[sp++];
        size_t lit_len = (size_t)(tok >> 4);
        size_t match_len, offset, i;

        if (lit_len == 15U) {
            uint8_t b;
            do {
                if (sp >= src_len) return -1;
                b = src[sp++];
                lit_len += b;
            } while (b == 255U);
        }

        if (sp + lit_len > src_len || dp + lit_len > dst_cap) {
            return -1;
        }
        memcpy(dst + dp, src + sp, lit_len);
        sp += lit_len;
        dp += lit_len;

        if (sp >= src_len) {
            break;
        }
        if (sp + 2U > src_len) {
            return -1;
        }
        offset = (size_t)src[sp] | ((size_t)src[sp + 1U] << 8);
        sp += 2U;
        if (offset == 0U || offset > dp) {
            return -1;
        }

        match_len = (size_t)(tok & 0x0FU) + 4U;
        if ((tok & 0x0FU) == 15U) {
            uint8_t b;
            do {
                if (sp >= src_len) return -1;
                b = src[sp++];
                match_len += b;
            } while (b == 255U);
        }

        if (dp + match_len > dst_cap) {
            return -1;
        }
        for (i = 0U; i < match_len; ++i) {
            dst[dp] = dst[dp - offset];
            dp++;
        }
    }
    return (int)dp;
}

int lz4_decompress_auto(const uint8_t *src, size_t src_len,
                        uint8_t *dst, size_t dst_cap)
{
    size_t sp, dp = 0U;
    uint8_t flg;
    int blk_csum;

    if (!src || !dst || src_len == 0U) {
        return -1;
    }
    if (src_len < 7U || le32(src) != LZ4_FRAME_MAGIC) {
        return lz4_decompress_block(src, src_len, dst, dst_cap);
    }

    flg = src[4];
    blk_csum = (flg & 0x10U) ? 1 : 0;
    sp = 6U;
    if (flg & 0x08U) { /* content size */
        sp += 8U;
    }
    if (flg & 0x01U) { /* dict id */
        sp += 4U;
    }
    sp += 1U; /* header checksum */
    if (sp > src_len) {
        return -1;
    }

    while (sp + 4U <= src_len) {
        uint32_t bsz = le32(src + sp);
        int uncomp;
        sp += 4U;
        if (bsz == 0U) {
            return (int)dp;
        }
        uncomp = (bsz & 0x80000000U) ? 1 : 0;
        bsz &= 0x7FFFFFFFU;
        if (sp + bsz > src_len) {
            return -1;
        }
        if (uncomp) {
            if (dp + bsz > dst_cap) return -1;
            memcpy(dst + dp, src + sp, bsz);
            dp += bsz;
        } else {
            int r = lz4_decompress_block(src + sp, bsz, dst + dp, dst_cap - dp);
            if (r < 0) return -1;
            dp += (size_t)r;
        }
        sp += bsz;
        if (blk_csum) {
            if (sp + 4U > src_len) return -1;
            sp += 4U;
        }
    }
    return (int)dp;
}
