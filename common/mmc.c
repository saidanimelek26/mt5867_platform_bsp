#include "mmc.h"
#include "gpt.h"
#include "libc.h"
#include "mt5867_drivers.h"

#define EMMC_DRIVER_MAGIC    0x1630U
#define EMMC_PARTITION_MAGIC 0x5840U

static uint32_t g_ramdisk_base;
static uint32_t g_ramdisk_size;
static mmc_dev_t g_mmc_dev;
static mmc_live_part_t g_live_parts[MMC_MAX_LIVE_PARTS];
static uint32_t g_live_part_count;
static const char *g_part_table_type = "static";

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int ramdisk_read(uint32_t lba, uint32_t count, void *buf)
{
    uint32_t off = lba * MMC_BLOCK_SIZE;
    uint32_t len = count * MMC_BLOCK_SIZE;

    if (!g_ramdisk_base || off + len > g_ramdisk_size || off + len < off) {
        return -1;
    }
    memcpy(buf, (const void *)(uintptr_t)(g_ramdisk_base + off), len);
    return 0;
}

static int ramdisk_write(uint32_t lba, uint32_t count, const void *buf)
{
    uint32_t off = lba * MMC_BLOCK_SIZE;
    uint32_t len = count * MMC_BLOCK_SIZE;

    if (!g_ramdisk_base || off + len > g_ramdisk_size || off + len < off) {
        return -1;
    }
    memcpy((void *)(uintptr_t)(g_ramdisk_base + off), buf, len);
    return 0;
}

void mmc_init(void)
{
    g_mmc_dev.name = "fcie0-unattached";
    g_mmc_dev.read_blocks = NULL;
    g_mmc_dev.write_blocks = NULL;
    g_mmc_dev.total_blocks = 0U;
    g_mmc_dev.initialized = 0;
    g_live_part_count = 0U;
    g_part_table_type = "static";
}

int mmc_scan_parts(void)
{
    uint8_t sec[MMC_BLOCK_SIZE];
    uint32_t i;

    g_live_part_count = 0U;
    g_part_table_type = "static";
    if (!g_mmc_dev.initialized) {
        return -1;
    }

    if (mmc_read(0U, 1U, sec) == 0 && rd_le16(&sec[0]) == EMMC_DRIVER_MAGIC) {
        for (i = 1U; i <= 63U && g_live_part_count < MMC_MAX_LIVE_PARTS; ++i) {
            if (mmc_read(i, 1U, sec) != 0) {
                break;
            }
            if (rd_le16(&sec[0]) != EMMC_PARTITION_MAGIC) {
                continue;
            }
            if (sec[0x10] == '\0') {
                continue;
            }
            {
                mmc_live_part_t *lp = &g_live_parts[g_live_part_count++];
                memset(lp, 0, sizeof(*lp));
                memcpy(lp->name, &sec[0x10], sizeof(lp->name) - 1U);
                lp->start_lba = rd_le32(&sec[0x08]);
                lp->block_count = rd_le32(&sec[0x0C]);
            }
        }
        if (g_live_part_count > 0U) {
            g_part_table_type = "mstar";
            return (int)g_live_part_count;
        }
    }

    if (mmc_read(1U, 1U, sec) == 0 &&
        rd_le32(&sec[0]) == 0x20494645UL && rd_le32(&sec[4]) == 0x54524150UL) {
        uint32_t num_ent = rd_le32(&sec[80]);
        uint32_t ent_sz = rd_le32(&sec[84]);
        uint32_t ent_lba = rd_le32(&sec[72]);
        if (ent_sz == 128U && num_ent > 0U) {
            uint32_t secs = (num_ent * 128U + 511U) >> 9;
            uint32_t s;
            if (secs > 16U) secs = 16U;
            for (s = 0U; s < secs && g_live_part_count < MMC_MAX_LIVE_PARTS; ++s) {
                uint32_t e;
                if (mmc_read(ent_lba + s, 1U, sec) != 0) break;
                for (e = 0U; e < 4U && g_live_part_count < MMC_MAX_LIVE_PARTS; ++e) {
                    const uint8_t *ep = &sec[e * 128U];
                    uint32_t first_lba = rd_le32(&ep[32]);
                    uint32_t last_lba = rd_le32(&ep[40]);
                    uint32_t k;
                    if (first_lba == 0U && last_lba == 0U) continue;
                    {
                        mmc_live_part_t *lp = &g_live_parts[g_live_part_count++];
                        memset(lp, 0, sizeof(*lp));
                        lp->start_lba = first_lba;
                        lp->block_count = last_lba - first_lba + 1U;
                        for (k = 0U; k < 31U; ++k) {
                            uint16_t ch = rd_le16(&ep[56U + k * 2U]);
                            if (ch == 0U) break;
                            lp->name[k] = (ch < 128U) ? (char)ch : '?';
                        }
                    }
                }
            }
            if (g_live_part_count > 0U) {
                g_part_table_type = "gpt";
                return (int)g_live_part_count;
            }
        }
    }
    return 0;
}

const char *mmc_part_table_type(void)
{
    return g_part_table_type;
}

int mmc_probe_fcie(void)
{
    uint32_t blocks = 0U;
    int rc = mt5867_fcie_card_init(&blocks);

    if (rc != 0) {
        return rc;
    }
    g_mmc_dev.name = "fcie0";
    g_mmc_dev.read_blocks = mt5867_fcie_read_blocks;
    g_mmc_dev.write_blocks = mt5867_fcie_write_blocks;
    g_mmc_dev.total_blocks = blocks;
    g_mmc_dev.initialized = 1;
    (void)mmc_scan_parts();
    return 0;
}

int mmc_attach_ramdisk(uint32_t base_addr, uint32_t size_bytes)
{
    if (base_addr == 0U || size_bytes < MMC_BLOCK_SIZE) {
        return -1;
    }
    g_ramdisk_base = base_addr;
    g_ramdisk_size = size_bytes;
    g_mmc_dev.name = "ramdisk0";
    g_mmc_dev.read_blocks = ramdisk_read;
    g_mmc_dev.write_blocks = ramdisk_write;
    g_mmc_dev.total_blocks = size_bytes >> 9;
    g_mmc_dev.initialized = 1;
    (void)mmc_scan_parts();
    return 0;
}

const mmc_dev_t *mmc_get_dev(void)
{
    return &g_mmc_dev;
}

const mt5867_part_entry_t *mmc_find_part(const char *name, uint32_t *out_lba_start)
{
    uint32_t cur_lba = 0x200U;
    size_t i;

    for (i = 0U; i < MT5867_EMMC_PART_COUNT; ++i) {
        const mt5867_part_entry_t *p = &mt5867_emmc_partitions[i];
        if (strcmp(p->name, name) == 0) {
            if (out_lba_start) {
                *out_lba_start = (p->flags & MT5867_PART_FLAG_BOOT1) ? 0U : cur_lba;
            }
            return p;
        }
        if ((p->flags & MT5867_PART_FLAG_BOOT1) == 0U) {
            cur_lba += (p->size_bytes + MMC_BLOCK_SIZE - 1U) >> 9;
        }
    }
    return NULL;
}

int mmc_lookup_part(const char *name, uint32_t *out_lba, uint32_t *out_blocks)
{
    uint32_t i;
    const mt5867_part_entry_t *sp;
    uint32_t slba = 0U;

    if (!name) {
        return -1;
    }
    for (i = 0U; i < g_live_part_count; ++i) {
        if (strcmp(g_live_parts[i].name, name) == 0) {
            if (out_lba) *out_lba = g_live_parts[i].start_lba;
            if (out_blocks) *out_blocks = g_live_parts[i].block_count;
            return 0;
        }
    }
    sp = mmc_find_part(name, &slba);
    if (!sp) {
        return -1;
    }
    if (out_lba) *out_lba = slba;
    if (out_blocks) *out_blocks = (sp->size_bytes + MMC_BLOCK_SIZE - 1U) >> 9;
    return 0;
}

int mmc_read(uint32_t lba, uint32_t count, void *buf)
{
    if (!g_mmc_dev.initialized || !g_mmc_dev.read_blocks) {
        return -1;
    }
    return g_mmc_dev.read_blocks(lba, count, buf);
}

int mmc_write(uint32_t lba, uint32_t count, const void *buf)
{
    if (!g_mmc_dev.initialized || !g_mmc_dev.write_blocks) {
        return -1;
    }
    return g_mmc_dev.write_blocks(lba, count, buf);
}

int mmc_read_part_continue(const char *name, uint32_t blk_off, uint32_t len, void *buf)
{
    uint32_t start_lba = 0U, part_blks = 0U;
    uint32_t full_blks, rem;

    if (mmc_lookup_part(name, &start_lba, &part_blks) != 0 || len == 0U || !buf) {
        return -1;
    }
    full_blks = len >> 9;
    rem = len & (MMC_BLOCK_SIZE - 1U);
    if (blk_off + full_blks + (rem ? 1U : 0U) > part_blks) {
        return -1;
    }
    if (full_blks > 0U) {
        if (mmc_read(start_lba + blk_off, full_blks, buf) != 0) {
            return -1;
        }
    }
    if (rem > 0U) {
        uint8_t tail[MMC_BLOCK_SIZE];
        if (mmc_read(start_lba + blk_off + full_blks, 1U, tail) != 0) {
            return -1;
        }
        memcpy((uint8_t *)buf + full_blks * MMC_BLOCK_SIZE, tail, rem);
    }
    return 0;
}

int mmc_write_part_continue(const char *name, uint32_t blk_off, uint32_t len, const void *buf)
{
    uint32_t start_lba = 0U, part_blks = 0U;
    uint32_t full_blks, rem;

    if (mmc_lookup_part(name, &start_lba, &part_blks) != 0 || len == 0U || !buf) {
        return -1;
    }
    full_blks = len >> 9;
    rem = len & (MMC_BLOCK_SIZE - 1U);
    if (blk_off + full_blks + (rem ? 1U : 0U) > part_blks) {
        return -1;
    }
    if (full_blks > 0U) {
        if (mmc_write(start_lba + blk_off, full_blks, buf) != 0) {
            return -1;
        }
    }
    if (rem > 0U) {
        uint8_t tail[MMC_BLOCK_SIZE];
        memset(tail, 0, sizeof(tail));
        memcpy(tail, (const uint8_t *)buf + full_blks * MMC_BLOCK_SIZE, rem);
        if (mmc_write(start_lba + blk_off + full_blks, 1U, tail) != 0) {
            return -1;
        }
    }
    return 0;
}

int mmc_read_part(const char *name, uint32_t offset, uint32_t len, void *buf)
{
    if ((offset & (MMC_BLOCK_SIZE - 1U)) != 0U) {
        return -1;
    }
    return mmc_read_part_continue(name, offset >> 9, len, buf);
}

int mmc_write_part(const char *name, uint32_t offset, uint32_t len, const void *buf)
{
    if ((offset & (MMC_BLOCK_SIZE - 1U)) != 0U) {
        return -1;
    }
    return mmc_write_part_continue(name, offset >> 9, len, buf);
}

int mmc_erase_part(const char *name, uint32_t blocks)
{
    uint32_t start_lba = 0U, max_blks = 0U, i;
    uint8_t zero[MMC_BLOCK_SIZE];

    if (mmc_lookup_part(name, &start_lba, &max_blks) != 0) {
        return -1;
    }
    if (blocks == 0U || blocks > max_blks) {
        blocks = max_blks;
    }
    memset(zero, 0, sizeof(zero));
    for (i = 0U; i < blocks; ++i) {
        if (mmc_write(start_lba + i, 1U, zero) != 0) {
            return -1;
        }
    }
    return 0;
}

void mmc_print_parts(void)
{
    uint32_t i;

    if (g_live_part_count > 0U) {
        kprintf("eMMC live partitions (%u, table=%s):\n", g_live_part_count, g_part_table_type);
        for (i = 0U; i < g_live_part_count; ++i) {
            const mmc_live_part_t *p = &g_live_parts[i];
            kprintf("  %-15s lba=0x%08x blks=0x%08x (%u KiB)\n",
                    p->name, p->start_lba, p->block_count, p->block_count >> 1);
        }
        return;
    }

    kprintf("eMMC partitions (%u, table=static):\n", (uint32_t)MT5867_EMMC_PART_COUNT);
    for (i = 0U; i < (uint32_t)MT5867_EMMC_PART_COUNT; ++i) {
        const mt5867_part_entry_t *p = &mt5867_emmc_partitions[i];
        kprintf("  %-15s 0x%08x", p->name, p->size_bytes);
        if (p->flags & MT5867_PART_FLAG_BOOT1)      kprintf(" BOOT1");
        if (p->flags & MT5867_PART_FLAG_BOOTCHAIN)  kprintf(" BOOT");
        if (p->flags & MT5867_PART_FLAG_SPARSE)     kprintf(" SPARSE");
        if (p->flags & MT5867_PART_FLAG_DUP_SCRIPT) kprintf(" DUP");
        kprintf("\n");
    }
}
