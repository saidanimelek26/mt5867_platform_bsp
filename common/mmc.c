#include "mmc.h"
#include "libc.h"
#include "mt5867_drivers.h"

static uint32_t g_ramdisk_base;
static uint32_t g_ramdisk_size;
static mmc_dev_t g_mmc_dev;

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

int mmc_read_part(const char *name, uint32_t offset, uint32_t len, void *buf)
{
    uint32_t start_lba = 0U;
    const mt5867_part_entry_t *p = mmc_find_part(name, &start_lba);
    uint32_t blk_cnt;

    if (!p || offset + len > p->size_bytes || (offset & (MMC_BLOCK_SIZE - 1U)) != 0U) {
        return -1;
    }
    blk_cnt = (len + MMC_BLOCK_SIZE - 1U) >> 9;
    return mmc_read(start_lba + (offset >> 9), blk_cnt, buf);
}

int mmc_write_part(const char *name, uint32_t offset, uint32_t len, const void *buf)
{
    uint32_t start_lba = 0U;
    const mt5867_part_entry_t *p = mmc_find_part(name, &start_lba);
    uint32_t blk_cnt;

    if (!p || offset + len > p->size_bytes || (offset & (MMC_BLOCK_SIZE - 1U)) != 0U) {
        return -1;
    }
    blk_cnt = (len + MMC_BLOCK_SIZE - 1U) >> 9;
    return mmc_write(start_lba + (offset >> 9), blk_cnt, buf);
}

int mmc_erase_part(const char *name, uint32_t blocks)
{
    uint32_t start_lba = 0U, max_blks, i;
    const mt5867_part_entry_t *p = mmc_find_part(name, &start_lba);
    uint8_t zero[MMC_BLOCK_SIZE];

    if (!p) {
        return -1;
    }
    max_blks = p->size_bytes >> 9;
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
    size_t i;

    kprintf("eMMC partitions (%u):\n", (uint32_t)MT5867_EMMC_PART_COUNT);
    for (i = 0U; i < MT5867_EMMC_PART_COUNT; ++i) {
        const mt5867_part_entry_t *p = &mt5867_emmc_partitions[i];
        kprintf("  %-15s 0x%08x", p->name, p->size_bytes);
        if (p->flags & MT5867_PART_FLAG_BOOT1)      kprintf(" BOOT1");
        if (p->flags & MT5867_PART_FLAG_BOOTCHAIN)  kprintf(" BOOT");
        if (p->flags & MT5867_PART_FLAG_SPARSE)     kprintf(" SPARSE");
        if (p->flags & MT5867_PART_FLAG_DUP_SCRIPT) kprintf(" DUP");
        kprintf("\n");
    }
}
