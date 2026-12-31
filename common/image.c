#include "image.h"
#include "libc.h"
#include "mt5867_drivers.h"

#define FDT_BEGIN_NODE  1U
#define FDT_END_NODE    2U
#define FDT_PROP        3U
#define FDT_NOP         4U
#define FDT_END         9U

static uint32_t be32(uint32_t v)
{
    return ((v & 0x000000FFU) << 24) |
           ((v & 0x0000FF00U) << 8)  |
           ((v & 0x00FF0000U) >> 8)  |
           ((v & 0xFF000000U) >> 24);
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int android_boot_inspect(uint32_t addr)
{
    const android_boot_img_hdr_t *h = (const android_boot_img_hdr_t *)(uintptr_t)addr;

    if (memcmp(h->magic, ANDROID_BOOT_MAGIC, ANDROID_BOOT_MAGIC_SIZE) != 0) {
        kprintf("No ANDROID! magic at 0x%08x\n", addr);
        return -1;
    }

    kprintf("Android boot image @ 0x%08x (hdr v%u)\n", addr, h->header_version);
    kprintf("  kernel:  size=0x%08x addr=0x%08x\n", h->kernel_size, h->kernel_addr);
    kprintf("  ramdisk: size=0x%08x addr=0x%08x\n", h->ramdisk_size, h->ramdisk_addr);
    kprintf("  second:  size=0x%08x addr=0x%08x\n", h->second_size, h->second_addr);
    kprintf("  tags:    0x%08x  page_size=%u\n", h->tags_addr, h->page_size);
    kprintf("  os_ver:  0x%08x\n", h->os_version);
    if (h->header_version >= 2U) {
        kprintf("  dtb:     size=0x%08x addr=0x%08x\n",
                h->dtb_size, (uint32_t)h->dtb_addr);
    }
    if (h->cmdline[0] != '\0') {
        char cmd[128];
        strncpy(cmd, (const char *)h->cmdline, sizeof(cmd) - 1U);
        cmd[sizeof(cmd) - 1U] = '\0';
        kprintf("  cmdline: %s\n", cmd);
    }
    return 0;
}

int fdt_get_node_prop_str(uint32_t addr, const char *node_name, const char *prop_name,
                          char *out, uint32_t out_len)
{
    const fdt_header_t *hdr = (const fdt_header_t *)(uintptr_t)addr;
    const uint8_t *base = (const uint8_t *)(uintptr_t)addr;
    uint32_t off, end, str_off;
    int depth = 0;
    int match_depth = 0;
    int want_root = (!node_name || node_name[0] == '\0' || strcmp(node_name, "/") == 0);

    if (be32(hdr->magic) != FDT_MAGIC || !out || out_len == 0U) {
        return -1;
    }

    off = be32(hdr->off_dt_struct);
    end = off + be32(hdr->size_dt_struct);
    str_off = be32(hdr->off_dt_strings);

    while (off + 4U <= end) {
        uint32_t tok = be32(*(const uint32_t *)(base + off));
        off += 4U;

        if (tok == FDT_BEGIN_NODE) {
            const char *nname = (const char *)(base + off);
            depth++;
            if ((want_root && depth == 1) ||
                (!want_root && depth == 2 && strcmp(nname, node_name) == 0)) {
                match_depth = depth;
            }
            while (off < end && base[off] != '\0') {
                off++;
            }
            off = (off + 4U) & ~3U;
        } else if (tok == FDT_END_NODE) {
            if (depth == match_depth) {
                match_depth = 0;
            }
            depth--;
            if (depth <= 0) {
                break;
            }
        } else if (tok == FDT_PROP) {
            uint32_t len, nameoff;
            const char *pname;
            if (off + 8U > end) {
                break;
            }
            len = be32(*(const uint32_t *)(base + off));
            nameoff = be32(*(const uint32_t *)(base + off + 4U));
            off += 8U;
            if (off + len > end) {
                break;
            }
            pname = (const char *)(base + str_off + nameoff);
            if (match_depth != 0 && depth == match_depth && strcmp(pname, prop_name) == 0) {
                uint32_t cpy = (len < out_len - 1U) ? len : (out_len - 1U);
                memcpy(out, base + off, cpy);
                out[cpy] = '\0';
                return 0;
            }
            off = (off + len + 3U) & ~3U;
        } else if (tok == FDT_NOP) {
            continue;
        } else if (tok == FDT_END) {
            break;
        } else {
            return -1;
        }
    }
    return -1;
}

int fdt_get_root_prop_str(uint32_t addr, const char *prop_name, char *out, uint32_t out_len)
{
    return fdt_get_node_prop_str(addr, "/", prop_name, out, out_len);
}

int fdt_ls(uint32_t addr)
{
    const fdt_header_t *hdr = (const fdt_header_t *)(uintptr_t)addr;
    const uint8_t *base = (const uint8_t *)(uintptr_t)addr;
    uint32_t off, end, str_off, shown = 0U;
    int depth = 0;

    if (be32(hdr->magic) != FDT_MAGIC) {
        kprintf("No FDT magic at 0x%08x\n", addr);
        return -1;
    }

    off = be32(hdr->off_dt_struct);
    end = off + be32(hdr->size_dt_struct);
    str_off = be32(hdr->off_dt_strings);

    while (off + 4U <= end && shown < 48U) {
        uint32_t tok = be32(*(const uint32_t *)(base + off));
        off += 4U;

        if (tok == FDT_BEGIN_NODE) {
            const char *nname = (const char *)(base + off);
            if (depth <= 2) {
                kprintf("  [d=%d] /%s\n", depth, nname);
                shown++;
            }
            depth++;
            while (off < end && base[off] != '\0') off++;
            off = (off + 4U) & ~3U;
        } else if (tok == FDT_END_NODE) {
            depth--;
            if (depth <= 0) break;
        } else if (tok == FDT_PROP) {
            uint32_t len, nameoff;
            const char *pname;
            if (off + 8U > end) break;
            len = be32(*(const uint32_t *)(base + off));
            nameoff = be32(*(const uint32_t *)(base + off + 4U));
            off += 8U;
            if (off + len > end) break;
            pname = (const char *)(base + str_off + nameoff);
            if (depth == 1) {
                kprintf("    .%s (%u B)\n", pname, len);
                shown++;
            }
            off = (off + len + 3U) & ~3U;
        } else if (tok == FDT_NOP) {
            continue;
        } else if (tok == FDT_END) {
            break;
        } else {
            return -1;
        }
    }
    return 0;
}

static uint32_t fdt_find_or_add_str(uint8_t *base, fdt_header_t *hdr, uint32_t buf_cap, const char *s)
{
    uint32_t str_off = be32(hdr->off_dt_strings);
    uint32_t str_sz = be32(hdr->size_dt_strings);
    uint32_t slen = (uint32_t)strlen(s) + 1U;
    uint32_t p = 0U;

    while (p < str_sz) {
        const char *cur = (const char *)(base + str_off + p);
        uint32_t clen = (uint32_t)strlen(cur) + 1U;
        if (strcmp(cur, s) == 0) {
            return p;
        }
        p += clen;
    }
    if (str_off + str_sz + slen > buf_cap) {
        return 0xFFFFFFFFU;
    }
    memcpy(base + str_off + str_sz, s, slen);
    hdr->size_dt_strings = be32(str_sz + slen);
    if (be32(hdr->totalsize) < str_off + str_sz + slen) {
        hdr->totalsize = be32(str_off + str_sz + slen);
    }
    return str_sz;
}

static int fdt_insert_struct_bytes(uint8_t *base, fdt_header_t *hdr, uint32_t buf_cap,
                                   uint32_t insert_off, uint32_t delta)
{
    uint32_t tot = be32(hdr->totalsize);
    uint32_t str_off = be32(hdr->off_dt_strings);
    uint32_t st_sz = be32(hdr->size_dt_struct);

    if (tot + delta > buf_cap || insert_off > tot) {
        return -1;
    }
    memmove(base + insert_off + delta, base + insert_off, tot - insert_off);
    hdr->size_dt_struct = be32(st_sz + delta);
    if (str_off >= insert_off) {
        hdr->off_dt_strings = be32(str_off + delta);
    }
    hdr->totalsize = be32(tot + delta);
    return 0;
}

static int fdt_append_prop_at(uint8_t *base, fdt_header_t *hdr, uint32_t buf_cap,
                              uint32_t insert_off, const char *prop_name,
                              const void *val, uint32_t vlen)
{
    uint32_t aligned = (vlen + 3U) & ~3U;
    uint32_t delta = 12U + aligned;
    uint32_t nameoff = fdt_find_or_add_str(base, hdr, buf_cap, prop_name);
    uint32_t *w;

    if (nameoff == 0xFFFFFFFFU) {
        return -1;
    }
    if (fdt_insert_struct_bytes(base, hdr, buf_cap, insert_off, delta) != 0) {
        return -1;
    }
    w = (uint32_t *)(base + insert_off);
    w[0] = be32(FDT_PROP);
    w[1] = be32(vlen);
    w[2] = be32(nameoff);
    memset(base + insert_off + 12U, 0, aligned);
    memcpy(base + insert_off + 12U, val, vlen);
    return (int)delta;
}

int fdt_patch_chosen(uint32_t addr, uint32_t buf_cap, const char *bootargs,
                     uint32_t initrd_start, uint32_t initrd_end)
{
    fdt_header_t *hdr = (fdt_header_t *)(uintptr_t)addr;
    uint8_t *base = (uint8_t *)(uintptr_t)addr;
    uint32_t off, end, chosen_end = 0U, root_end = 0U;
    int depth = 0, in_chosen = 0;
    int rc;

    if (be32(hdr->magic) != FDT_MAGIC) {
        return -1;
    }

    off = be32(hdr->off_dt_struct);
    end = off + be32(hdr->size_dt_struct);

    while (off + 4U <= end) {
        uint32_t tok = be32(*(const uint32_t *)(base + off));
        uint32_t tok_off = off;
        off += 4U;

        if (tok == FDT_BEGIN_NODE) {
            const char *nname = (const char *)(base + off);
            depth++;
            if (depth == 2 && strcmp(nname, "chosen") == 0) {
                in_chosen = 1;
            }
            while (off < end && base[off] != '\0') off++;
            off = (off + 4U) & ~3U;
        } else if (tok == FDT_END_NODE) {
            if (in_chosen && depth == 2) {
                chosen_end = tok_off;
                in_chosen = 0;
            } else if (depth == 1) {
                root_end = tok_off;
                break;
            }
            depth--;
        } else if (tok == FDT_PROP) {
            uint32_t len = be32(*(const uint32_t *)(base + off));
            uint32_t nameoff = be32(*(const uint32_t *)(base + off + 4U));
            uint32_t next = (off + 8U + len + 3U) & ~3U;
            if (in_chosen) {
                const char *pname = (const char *)(base + be32(hdr->off_dt_strings) + nameoff);
                if ((bootargs && strcmp(pname, "bootargs") == 0) ||
                    (initrd_end > initrd_start &&
                     (strcmp(pname, "linux,initrd-start") == 0 ||
                      strcmp(pname, "linux,initrd-end") == 0))) {
                    uint32_t p;
                    for (p = tok_off; p < next; p += 4U) {
                        *(uint32_t *)(base + p) = be32(FDT_NOP);
                    }
                }
            }
            off = next;
        } else if (tok == FDT_NOP) {
            continue;
        } else if (tok == FDT_END) {
            break;
        } else {
            return -1;
        }
    }

    if (chosen_end == 0U) {
        uint32_t node_sz = 16U;
        if (root_end == 0U) return -1;
        if (fdt_insert_struct_bytes(base, hdr, buf_cap, root_end, node_sz) != 0) {
            return -1;
        }
        *(uint32_t *)(base + root_end) = be32(FDT_BEGIN_NODE);
        memcpy(base + root_end + 4U, "chosen\0\0", 8U);
        *(uint32_t *)(base + root_end + 12U) = be32(FDT_END_NODE);
        chosen_end = root_end + 12U;
    }

    if (bootargs && bootargs[0] != '\0') {
        rc = fdt_append_prop_at(base, hdr, buf_cap, chosen_end, "bootargs",
                                bootargs, (uint32_t)strlen(bootargs) + 1U);
        if (rc < 0) return -1;
        chosen_end += (uint32_t)rc;
    }
    if (initrd_end > initrd_start) {
        uint32_t v0 = be32(initrd_start);
        uint32_t v1 = be32(initrd_end);
        rc = fdt_append_prop_at(base, hdr, buf_cap, chosen_end, "linux,initrd-start", &v0, 4U);
        if (rc < 0) return -1;
        chosen_end += (uint32_t)rc;
        rc = fdt_append_prop_at(base, hdr, buf_cap, chosen_end, "linux,initrd-end", &v1, 4U);
        if (rc < 0) return -1;
    }
    kprintf("FDT patched @ 0x%08x (totalsize=%u)\n", addr, be32(hdr->totalsize));
    return 0;
}

int fdt_inspect(uint32_t addr)
{
    const fdt_header_t *hdr = (const fdt_header_t *)(uintptr_t)addr;
    char prop[128];

    if (be32(hdr->magic) == DT_TABLE_MAGIC) {
        const dt_table_header_t *th = (const dt_table_header_t *)(uintptr_t)addr;
        uint32_t cnt = be32(th->dt_entry_count);
        uint32_t ent_off = be32(th->dt_entries_offset);
        uint32_t ent_sz = be32(th->dt_entry_size);
        uint32_t i;

        kprintf("DT_TABLE @ 0x%08x (total=0x%x entries=%u page=%u)\n",
                addr, be32(th->total_size), cnt, be32(th->page_size));
        for (i = 0U; i < cnt && i < 8U; ++i) {
            const dt_table_entry_t *e = (const dt_table_entry_t *)(uintptr_t)(addr + ent_off + i * ent_sz);
            uint32_t dt_off = be32(e->dt_offset);
            uint32_t dt_sz = be32(e->dt_size);
            kprintf("  entry[%u]: off=0x%x size=0x%x id=0x%x rev=0x%x\n",
                    i, dt_off, dt_sz, be32(e->id), be32(e->rev));
            if (i == 0U && dt_off > 0U && dt_sz >= sizeof(fdt_header_t)) {
                return fdt_inspect(addr + dt_off);
            }
        }
        return 0;
    }

    if (be32(hdr->magic) != FDT_MAGIC) {
        kprintf("No FDT magic at 0x%08x\n", addr);
        return -1;
    }

    kprintf("FDT @ 0x%08x\n", addr);
    kprintf("  totalsize:  %u bytes (0x%x)\n", be32(hdr->totalsize), be32(hdr->totalsize));
    kprintf("  version:    %u (last_comp=%u)\n",
            be32(hdr->version), be32(hdr->last_comp_version));
    kprintf("  struct:     off=0x%x size=0x%x\n",
            be32(hdr->off_dt_struct), be32(hdr->size_dt_struct));
    kprintf("  strings:    off=0x%x size=0x%x\n",
            be32(hdr->off_dt_strings), be32(hdr->size_dt_strings));

    if (fdt_get_root_prop_str(addr, "model", prop, sizeof(prop)) == 0) {
        kprintf("  model:      %s\n", prop);
    }
    if (fdt_get_root_prop_str(addr, "compatible", prop, sizeof(prop)) == 0) {
        kprintf("  compatible: %s\n", prop);
    }
    if (fdt_get_node_prop_str(addr, "chosen", "bootargs", prop, sizeof(prop)) == 0) {
        kprintf("  bootargs:   %s\n", prop);
    }
    return 0;
}

int mboot_hdr_inspect(uint32_t addr)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)addr;
    uint32_t magic = rd_le32(&p[0x1C]);
    char ver[40];
    uint32_t i;

    if (magic != MBOOT_CHUNK_MAGIC) {
        kprintf("No MBOOT chunk magic at 0x%08x (got 0x%08x)\n", addr, magic);
        return -1;
    }

    for (i = 0U; i < sizeof(ver) - 1U; ++i) {
        uint8_t c = p[0xB0U + i];
        if (c < 0x20U || c > 0x7EU) break;
        ver[i] = (char)c;
    }
    ver[i] = '\0';

    kprintf("MBOOT chunk @ 0x%08x (magic=0x%08x flags=0x%x)\n",
            addr, magic, rd_le32(&p[0x18]));
    kprintf("  uboot: rom=0x%08x..0x%08x ram=0x%08x..0x%08x entry=0x%08x\n",
            rd_le32(&p[0x00]), rd_le32(&p[0x0C]),
            rd_le32(&p[0x04]), rd_le32(&p[0x08]), rd_le32(&p[0x10]));
    kprintf("  logo0: off=0x%08x size=0x%x\n", rd_le32(&p[0x9C]), rd_le32(&p[0xA0]));
    kprintf("  logo1: off=0x%08x size=0x%x\n", rd_le32(&p[0xA4]), rd_le32(&p[0xA8]));
    if (ver[0] != '\0') {
        kprintf("  ver:   %s\n", ver);
    }
    return 0;
}

static uint32_t align_up(uint32_t v, uint32_t pg)
{
    return (v + pg - 1U) & ~(pg - 1U);
}

int android_boot_execute(uint32_t addr, int dry_run)
{
    const android_boot_img_hdr_t *h = (const android_boot_img_hdr_t *)(uintptr_t)addr;
    uint32_t pg, off, k_off, r_off, s_off, dtbo_off, dtb_off;
    uint32_t dtb_dst = 0U;

    if (memcmp(h->magic, ANDROID_BOOT_MAGIC, ANDROID_BOOT_MAGIC_SIZE) != 0) {
        kprintf("bootm: invalid ANDROID! magic at 0x%08x\n", addr);
        return -1;
    }
    pg = h->page_size;
    if (pg < 512U || (pg & (pg - 1U)) != 0U) {
        kprintf("bootm: bad page_size %u\n", pg);
        return -1;
    }

    off = pg;
    k_off = off;
    off += align_up(h->kernel_size, pg);
    r_off = off;
    off += align_up(h->ramdisk_size, pg);
    s_off = off;
    off += align_up(h->second_size, pg);
    dtbo_off = off;
    if (h->header_version >= 1U) {
        off += align_up(h->recovery_dtbo_size, pg);
    }
    dtb_off = off;
    (void)s_off;
    (void)dtbo_off;

    if (h->kernel_size > 0U && h->kernel_addr != 0U) {
        memcpy((void *)(uintptr_t)h->kernel_addr,
               (const void *)(uintptr_t)(addr + k_off), h->kernel_size);
    }
    if (h->ramdisk_size > 0U && h->ramdisk_addr != 0U) {
        memcpy((void *)(uintptr_t)h->ramdisk_addr,
               (const void *)(uintptr_t)(addr + r_off), h->ramdisk_size);
    }
    if (h->header_version >= 2U && h->dtb_size > 0U && h->dtb_addr != 0U) {
        uint32_t src_dtb = addr + dtb_off;
        uint32_t src_sz = h->dtb_size;
        const dt_table_header_t *th = (const dt_table_header_t *)(uintptr_t)src_dtb;

        dtb_dst = (uint32_t)h->dtb_addr;
        if (be32(th->magic) == DT_TABLE_MAGIC && be32(th->dt_entry_count) > 0U) {
            const dt_table_entry_t *e = (const dt_table_entry_t *)(uintptr_t)(src_dtb + be32(th->dt_entries_offset));
            src_dtb += be32(e->dt_offset);
            src_sz = be32(e->dt_size);
        }
        memcpy((void *)(uintptr_t)dtb_dst, (const void *)(uintptr_t)src_dtb, src_sz);
    } else {
        dtb_dst = h->tags_addr;
    }

    kprintf("bootm: entry=0x%08x ramdisk=0x%08x dtb=0x%08x%s\n",
            h->kernel_addr, h->ramdisk_addr, dtb_dst, dry_run ? " (dry-run)" : "");

    if (dry_run) {
        return 0;
    }

    {
        typedef void (*linux_entry_t)(uint32_t zero, uint32_t arch_id, uint32_t fdt_addr);
        linux_entry_t entry = (linux_entry_t)(uintptr_t)h->kernel_addr;
        __asm__ volatile ("cpsid if" ::: "memory");
        entry(0U, 0xFFFFFFFFU, dtb_dst);
    }
    return 0;
}

uint32_t boot_go(uint32_t addr)
{
    typedef uint32_t (*fn_t)(void);
    fn_t fn = (fn_t)(uintptr_t)addr;
    return fn();
}
