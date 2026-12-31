#include "boot.h"
#include "mmc.h"
#include "bcb.h"
#include "env.h"
#include "image.h"
#include "libc.h"
#include "mt5867_mmap.h"
#include "mt5867_drivers.h"

#define RTPM_BIN_SIZE 0x00010000UL

int mt5867_rtpm_load_and_start(void)
{
    uint32_t lba = 0U, blks = 0U;

    if (mmc_lookup_part("RTPM", &lba, &blks) != 0 || blks < (RTPM_BIN_SIZE >> 9)) {
        kprintf("RTPM: partition not found\n");
        return -1;
    }
    if (mmc_read(lba, RTPM_BIN_SIZE >> 9, (void *)(uintptr_t)MT5867_MI_PM51_PHYS) != 0) {
        kprintf("RTPM: read failed\n");
        return -1;
    }
    mt5867_dma_sync_to_dev((uint32_t)MT5867_MI_PM51_PHYS, RTPM_BIN_SIZE);
    mt5867_pm51_boot((uint32_t)(MT5867_MI_PM51_PHYS - MT5867_SDRAM_BASE));
    kprintf("RTPM: started PM51 @ 0x%08x\n", (uint32_t)MT5867_MI_PM51_PHYS);
    return 0;
}

int mt5867_bootcheck(const char *override_part, int dry_run)
{
    const char *part = "boot";
    uint32_t part_lba = 0U, part_blks = 0U;
    uint32_t misc_lba = 0U, misc_blks = 0U;
    uint32_t load_addr = (uint32_t)MT5867_KERNEL_LOAD_ADDR;
    uint32_t total_sz, need_blks;
    const android_boot_img_hdr_t *hdr;
    const char *v;

    if (!mmc_get_dev()->initialized) {
        if (mmc_probe_fcie() != 0) {
            kprintf("bootcheck: eMMC init failed\n");
            return -1;
        }
    }

    v = env_get("env_emmc_auto");
    if (v && strcmp(v, "1") == 0) {
        (void)env_load_emmc();
    }

    if (!override_part) {
        uint32_t str_entry = 0U;
        v = env_get("str_auto");
        if (v && strcmp(v, "1") == 0 && mt5867_str_check(&str_entry)) {
            kprintf("bootcheck: STR resume -> 0x%08x%s\n",
                    str_entry, dry_run ? " (dry-run)" : "");
            if (dry_run) {
                return 0;
            }
            mt5867_serial_flush();
            mt5867_cleanup_before_linux();
            (void)boot_go(str_entry);
            return 0;
        }
    }

    if (override_part && override_part[0] != '\0') {
        part = override_part;
    } else {
        v = env_get("bootmode");
        if (v && strcmp(v, "recovery") == 0) {
            part = "recovery";
        } else if (mmc_lookup_part("misc", &misc_lba, &misc_blks) == 0 && misc_blks >= 4U) {
            bootloader_message_t bcb;
            if (bcb_read(misc_lba, &bcb) == 0 &&
                strncmp(bcb.command, "boot-recovery", 13U) == 0) {
                kprintf("bootcheck: BCB requests recovery\n");
                part = "recovery";
            }
        }
        v = env_get("sar_recovery");
        if (v && strcmp(v, "1") == 0 && mt5867_sar_get_adc(0U) < 0x20U) {
            kprintf("bootcheck: SAR key requests recovery\n");
            part = "recovery";
        }
    }

    v = env_get("rtpm_load");
    if (v && strcmp(v, "1") == 0) {
        (void)mt5867_rtpm_load_and_start();
    }

    if (mmc_lookup_part(part, &part_lba, &part_blks) != 0) {
        kprintf("bootcheck: partition '%s' not found\n", part);
        return -1;
    }

    kprintf("bootcheck: loading '%s' (table=%s lba=0x%x) -> 0x%08x\n",
            part, mmc_part_table_type(), part_lba, load_addr);

    if (mmc_read(part_lba, 8U, (void *)(uintptr_t)load_addr) != 0) {
        kprintf("bootcheck: header read failed\n");
        return -1;
    }

    hdr = (const android_boot_img_hdr_t *)(uintptr_t)load_addr;
    total_sz = android_boot_total_size(hdr);
    if (total_sz == 0U) {
        kprintf("bootcheck: invalid boot header in '%s'\n", part);
        return -1;
    }
    if (load_addr + total_sz > (uint32_t)MT5867_MBOOT_TEXT_BASE) {
        kprintf("bootcheck: image 0x%x overlaps bootloader\n", total_sz);
        return -1;
    }

    need_blks = (total_sz + MMC_BLOCK_SIZE - 1U) >> 9;
    if (need_blks > part_blks) {
        kprintf("bootcheck: image 0x%x exceeds partition '%s'\n", total_sz, part);
        return -1;
    }
    if (need_blks > 8U) {
        if (mmc_read(part_lba + 8U, need_blks - 8U,
                     (void *)(uintptr_t)(load_addr + 8U * MMC_BLOCK_SIZE)) != 0) {
            kprintf("bootcheck: payload read failed\n");
            return -1;
        }
    }

    kprintf("bootcheck: loaded %u bytes (%u blks) from '%s'\n", total_sz, need_blks, part);
    return android_boot_execute(load_addr, dry_run);
}
