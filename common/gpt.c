#include "gpt.h"
#include "mmc.h"
#include "libc.h"
#include "mt5867_drivers.h"

#define GPT_SIG_LO          0x20494645UL
#define GPT_SIG_HI          0x54524150UL
#define GPT_MAX_ENTRIES     64U
#define GPT_ENTRY_SIZE      128U
#define GPT_ENTRIES_LBA     2U
#define GPT_ENTRIES_SECTORS ((GPT_MAX_ENTRIES * GPT_ENTRY_SIZE) / 512U)

typedef struct __attribute__((packed)) {
    uint32_t sig_lo;
    uint32_t sig_hi;
    uint32_t revision;
    uint32_t header_size;
    uint32_t header_crc32;
    uint32_t reserved;
    uint64_t my_lba;
    uint64_t alt_lba;
    uint64_t first_usable_lba;
    uint64_t last_usable_lba;
    uint8_t  disk_guid[16];
    uint64_t part_entries_lba;
    uint32_t num_entries;
    uint32_t entry_size;
    uint32_t entries_crc32;
} gpt_hdr_t;

typedef struct __attribute__((packed)) {
    uint8_t  type_guid[16];
    uint8_t  part_guid[16];
    uint64_t first_lba;
    uint64_t last_lba;
    uint64_t attrs;
    uint8_t  name[72];
} gpt_entry_t;

static const uint8_t k_linux_data_guid[16] = {
    0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
    0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7,
};

static uint8_t g_gpt_buf[GPT_MAX_ENTRIES * GPT_ENTRY_SIZE];

static void utf16_to_ascii(const uint8_t *src, char *dst, size_t max_len)
{
    size_t i;
    for (i = 0U; i + 1U < max_len && i < 36U; ++i) {
        uint16_t ch = (uint16_t)((uint16_t)src[i * 2U] | ((uint16_t)src[i * 2U + 1U] << 8));
        if (ch == 0U) break;
        dst[i] = (ch < 128U) ? (char)ch : '?';
    }
    dst[i] = '\0';
}

static void ascii_to_utf16(const char *src, uint8_t *dst)
{
    size_t i;
    for (i = 0U; i < 35U && src[i] != '\0'; ++i) {
        dst[i * 2U] = (uint8_t)src[i];
        dst[i * 2U + 1U] = 0U;
    }
    dst[i * 2U] = 0U;
    dst[i * 2U + 1U] = 0U;
}

int gpt_write_default(void)
{
    const mmc_dev_t *dev = mmc_get_dev();
    uint8_t sec[512];
    gpt_hdr_t *hdr = (gpt_hdr_t *)sec;
    gpt_entry_t *ents = (gpt_entry_t *)g_gpt_buf;
    uint32_t cur_lba = 0x200U;
    uint32_t idx = 0U;
    size_t i;

    if (!dev->initialized || dev->total_blocks < 0x400U) {
        return -1;
    }

    memset(sec, 0, sizeof(sec));
    sec[446 + 4] = 0xEEU;
    sec[446 + 8] = 1U;
    sec[446 + 12] = 0xFFU;
    sec[446 + 13] = 0xFFU;
    sec[446 + 14] = 0xFFU;
    sec[446 + 15] = 0xFFU;
    sec[510] = 0x55U;
    sec[511] = 0xAAU;
    if (mmc_write(0U, 1U, sec) != 0) {
        return -1;
    }

    memset(g_gpt_buf, 0, sizeof(g_gpt_buf));
    for (i = 0U; i < MT5867_EMMC_PART_COUNT && idx < GPT_MAX_ENTRIES; ++i) {
        const mt5867_part_entry_t *p = &mt5867_emmc_partitions[i];
        uint32_t blks;
        if (p->flags & MT5867_PART_FLAG_BOOT1) {
            continue;
        }
        blks = (p->size_bytes + 511U) >> 9;
        memcpy(ents[idx].type_guid, k_linux_data_guid, 16U);
        ents[idx].part_guid[0] = (uint8_t)(idx + 1U);
        ents[idx].part_guid[15] = 0x67U;
        ents[idx].first_lba = (uint64_t)cur_lba;
        ents[idx].last_lba = (uint64_t)(cur_lba + blks - 1U);
        ascii_to_utf16(p->name, ents[idx].name);
        cur_lba += blks;
        idx++;
    }

    if (mmc_write(GPT_ENTRIES_LBA, GPT_ENTRIES_SECTORS, g_gpt_buf) != 0) {
        return -1;
    }

    memset(sec, 0, sizeof(sec));
    hdr->sig_lo = GPT_SIG_LO;
    hdr->sig_hi = GPT_SIG_HI;
    hdr->revision = 0x00010000U;
    hdr->header_size = 92U;
    hdr->my_lba = 1U;
    hdr->alt_lba = (uint64_t)(dev->total_blocks - 1U);
    hdr->first_usable_lba = 34U;
    hdr->last_usable_lba = (uint64_t)(dev->total_blocks - 34U);
    hdr->disk_guid[0] = 0x58U;
    hdr->disk_guid[1] = 0x67U;
    hdr->part_entries_lba = GPT_ENTRIES_LBA;
    hdr->num_entries = GPT_MAX_ENTRIES;
    hdr->entry_size = GPT_ENTRY_SIZE;
    hdr->entries_crc32 = crc32_calc(0U, g_gpt_buf, sizeof(g_gpt_buf));
    hdr->header_crc32 = 0U;
    hdr->header_crc32 = crc32_calc(0U, hdr, hdr->header_size);

    if (mmc_write(1U, 1U, sec) != 0) {
        return -1;
    }
    kprintf("GPT written (%u entries, crc=0x%08x)\n", idx, hdr->header_crc32);
    return 0;
}

static int gpt_load_and_verify(gpt_hdr_t *out_hdr)
{
    uint8_t sec[512];
    gpt_hdr_t tmp;
    uint32_t saved_crc, calc_crc, n_ents, n_secs;

    if (mmc_read(1U, 1U, sec) != 0) {
        return -1;
    }
    memcpy(&tmp, sec, sizeof(tmp));
    if (tmp.sig_lo != GPT_SIG_LO || tmp.sig_hi != GPT_SIG_HI || tmp.header_size < 92U) {
        return -2;
    }
    saved_crc = tmp.header_crc32;
    tmp.header_crc32 = 0U;
    calc_crc = crc32_calc(0U, &tmp, tmp.header_size);
    if (calc_crc != saved_crc) {
        return -3;
    }

    n_ents = (tmp.num_entries < GPT_MAX_ENTRIES) ? tmp.num_entries : GPT_MAX_ENTRIES;
    n_secs = (n_ents * GPT_ENTRY_SIZE + 511U) >> 9;
    if (mmc_read((uint32_t)tmp.part_entries_lba, n_secs, g_gpt_buf) != 0) {
        return -4;
    }
    if (tmp.num_entries <= GPT_MAX_ENTRIES) {
        if (crc32_calc(0U, g_gpt_buf, n_ents * GPT_ENTRY_SIZE) != tmp.entries_crc32) {
            return -5;
        }
    }
    tmp.header_crc32 = saved_crc;
    *out_hdr = tmp;
    return 0;
}

int gpt_inspect(void)
{
    gpt_hdr_t hdr;
    const gpt_entry_t *ents = (const gpt_entry_t *)g_gpt_buf;
    uint32_t i, shown = 0U;
    int rc = gpt_load_and_verify(&hdr);

    if (rc != 0) {
        kprintf("GPT invalid (%d)\n", rc);
        return rc;
    }
    kprintf("GPT valid: entries=%u crc=0x%08x\n", hdr.num_entries, hdr.header_crc32);
    for (i = 0U; i < hdr.num_entries && i < GPT_MAX_ENTRIES; ++i) {
        char name[40];
        if (ents[i].first_lba == 0U && ents[i].last_lba == 0U) {
            continue;
        }
        utf16_to_ascii(ents[i].name, name, sizeof(name));
        if (shown < 12U) {
            kprintf("  [%02u] %-15s lba=0x%08x..0x%08x\n",
                    i, name, (uint32_t)ents[i].first_lba, (uint32_t)ents[i].last_lba);
        }
        shown++;
    }
    kprintf("  total active=%u\n", shown);
    return 0;
}

int gpt_find_part(const char *name, uint32_t *start_lba, uint32_t *num_lbas)
{
    gpt_hdr_t hdr;
    const gpt_entry_t *ents = (const gpt_entry_t *)g_gpt_buf;
    uint32_t i;

    if (!name || gpt_load_and_verify(&hdr) != 0) {
        return -1;
    }
    for (i = 0U; i < hdr.num_entries && i < GPT_MAX_ENTRIES; ++i) {
        char ename[40];
        if (ents[i].first_lba == 0U && ents[i].last_lba == 0U) {
            continue;
        }
        utf16_to_ascii(ents[i].name, ename, sizeof(ename));
        if (strcmp(ename, name) == 0) {
            if (start_lba) *start_lba = (uint32_t)ents[i].first_lba;
            if (num_lbas) *num_lbas = (uint32_t)(ents[i].last_lba - ents[i].first_lba + 1U);
            return 0;
        }
    }
    return -1;
}
