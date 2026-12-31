#ifndef MT5867_MMC_H
#define MT5867_MMC_H

#include <stdint.h>
#include <stddef.h>
#include "mt5867_partitions.h"

#define MMC_BLOCK_SIZE      512U
#define MMC_MAX_LIVE_PARTS  64U

typedef struct {
    const char *name;
    int (*read_blocks)(uint32_t lba, uint32_t count, void *buf);
    int (*write_blocks)(uint32_t lba, uint32_t count, const void *buf);
    uint32_t total_blocks;
    int initialized;
} mmc_dev_t;

typedef struct {
    char     name[32];
    uint32_t start_lba;
    uint32_t block_count;
    uint32_t flags;
} mmc_live_part_t;

void                        mmc_init(void);
int                         mmc_probe_fcie(void);
int                         mmc_attach_ramdisk(uint32_t base_addr, uint32_t size_bytes);
const mmc_dev_t            *mmc_get_dev(void);
int                         mmc_scan_parts(void);
const char                 *mmc_part_table_type(void);
int                         mmc_lookup_part(const char *name, uint32_t *out_lba, uint32_t *out_blocks);
const mt5867_part_entry_t  *mmc_find_part(const char *name, uint32_t *out_lba_start);
int                         mmc_read(uint32_t lba, uint32_t count, void *buf);
int                         mmc_write(uint32_t lba, uint32_t count, const void *buf);
int                         mmc_read_part(const char *name, uint32_t offset, uint32_t len, void *buf);
int                         mmc_write_part(const char *name, uint32_t offset, uint32_t len, const void *buf);
int                         mmc_read_part_continue(const char *name, uint32_t blk_off, uint32_t len, void *buf);
int                         mmc_write_part_continue(const char *name, uint32_t blk_off, uint32_t len, const void *buf);
int                         mmc_erase_part(const char *name, uint32_t blocks);
void                        mmc_print_parts(void);

#endif /* MT5867_MMC_H */
