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

int fdt_get_root_prop_str(uint32_t addr, const char *prop_name, char *out, uint32_t out_len)
{
    const fdt_header_t *hdr = (const fdt_header_t *)(uintptr_t)addr;
    const uint8_t *base = (const uint8_t *)(uintptr_t)addr;
    uint32_t off, end, str_off;
    int depth = 0;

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
            depth++;
            while (off < end && base[off] != '\0') {
                off++;
            }
            off = (off + 4U) & ~3U;
        } else if (tok == FDT_END_NODE) {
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
            if (depth == 1 && strcmp(pname, prop_name) == 0) {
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

int fdt_inspect(uint32_t addr)
{
    const fdt_header_t *hdr = (const fdt_header_t *)(uintptr_t)addr;
    char prop[96];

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
