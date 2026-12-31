#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_drivers.h"
#include "libc.h"

#define OSD_MAX_BYTES 0x00400000UL

typedef struct {
    uint32_t fb_addr;
    uint32_t width;
    uint32_t height;
    int      ready;
} osd_ctx_t;

static osd_ctx_t g_osd;

int mt5867_osd_create(uint32_t fb_addr, uint32_t width, uint32_t height)
{
    uint32_t pixels, bytes;

    if (fb_addr == 0U) {
        fb_addr = (uint32_t)MT5867_BOOTLOGO_BUF_PHYS;
    }
    if (width == 0U || height == 0U || width > 1920U || height > 1080U) {
        return -1;
    }
    pixels = width * height;
    bytes = pixels * 4U;
    if (bytes > OSD_MAX_BYTES) {
        return -1;
    }

    memset((void *)(uintptr_t)fb_addr, 0, bytes);
    g_osd.fb_addr = fb_addr;
    g_osd.width = width;
    g_osd.height = height;
    g_osd.ready = 1;
    kprintf("OSD created: fb=0x%08x %ux%u ARGB8888 (%u bytes)\n",
            fb_addr, width, height, bytes);
    return 0;
}

int mt5867_osd_draw_pixel(uint32_t x, uint32_t y, uint32_t argb)
{
    uint32_t *fb;

    if (!g_osd.ready || x >= g_osd.width || y >= g_osd.height) {
        return -1;
    }
    fb = (uint32_t *)(uintptr_t)g_osd.fb_addr;
    fb[y * g_osd.width + x] = argb;
    return 0;
}

int mt5867_osd_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t argb)
{
    uint32_t *fb;
    uint32_t r, c;

    if (!g_osd.ready || x >= g_osd.width || y >= g_osd.height) {
        return -1;
    }
    if (x + w > g_osd.width) w = g_osd.width - x;
    if (y + h > g_osd.height) h = g_osd.height - y;

    fb = (uint32_t *)(uintptr_t)g_osd.fb_addr;
    for (r = 0U; r < h; ++r) {
        uint32_t *row = fb + (y + r) * g_osd.width + x;
        for (c = 0U; c < w; ++c) {
            row[c] = argb;
        }
    }
    return 0;
}

int mt5867_osd_draw_progress(uint32_t pct)
{
    uint32_t bx, by, bw, bh, fill_w;

    if (!g_osd.ready) {
        return -1;
    }
    if (pct > 100U) {
        pct = 100U;
    }
    bw = (g_osd.width * 6U) / 10U;
    bh = (g_osd.height >= 32U) ? 16U : (g_osd.height / 2U);
    if (bw < 8U || bh < 4U) {
        return -1;
    }
    bx = (g_osd.width - bw) / 2U;
    by = (g_osd.height * 3U) / 4U;
    if (by + bh > g_osd.height) {
        by = g_osd.height - bh;
    }

    (void)mt5867_osd_draw_rect(bx, by, bw, bh, 0xFF202020U);
    fill_w = (bw * pct) / 100U;
    if (fill_w > 0U) {
        (void)mt5867_osd_draw_rect(bx, by, fill_w, bh, 0xFF00CC44U);
    }
    kprintf("OSD progress: %u%% (%ux%u @ %u,%u)\n", pct, fill_w, bh, bx, by);
    return 0;
}

int mt5867_jpeg_inspect(uint32_t addr, uint32_t max_len)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)addr;
    uint32_t off = 2U;
    uint32_t width = 0U, height = 0U, prec = 0U, comps = 0U;
    int jfif = 0;

    if (max_len == 0U) {
        max_len = 65536U;
    }
    if (max_len < 16U || p[0] != 0xFFU || p[1] != 0xD8U) {
        kprintf("No JPEG SOI at 0x%08x\n", addr);
        return -1;
    }

    while (off + 4U <= max_len) {
        uint8_t mk;
        uint32_t seg_len;

        if (p[off] != 0xFFU) {
            break;
        }
        while (off < max_len && p[off] == 0xFFU) {
            off++;
        }
        if (off >= max_len) {
            break;
        }
        mk = p[off++];
        if (mk == 0xD9U || mk == 0xDAU) {
            break;
        }
        if (off + 2U > max_len) {
            break;
        }
        seg_len = ((uint32_t)p[off] << 8) | (uint32_t)p[off + 1U];
        if (seg_len < 2U || off + seg_len > max_len) {
            break;
        }
        if (mk == 0xE0U && seg_len >= 7U && memcmp(&p[off + 2U], "JFIF\0", 5U) == 0) {
            jfif = 1;
        } else if ((mk == 0xC0U || mk == 0xC2U) && seg_len >= 8U) {
            prec = p[off + 2U];
            height = ((uint32_t)p[off + 3U] << 8) | (uint32_t)p[off + 4U];
            width = ((uint32_t)p[off + 5U] << 8) | (uint32_t)p[off + 6U];
            comps = p[off + 7U];
            break;
        }
        off += seg_len;
    }

    kprintf("JPEG @ 0x%08x: %s %ux%u prec=%u comps=%u\n",
            addr, jfif ? "JFIF" : "RAW", width, height, prec, comps);
    return (width > 0U && height > 0U) ? 0 : -1;
}
