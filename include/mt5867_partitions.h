#ifndef MT5867_PARTITIONS_H
#define MT5867_PARTITIONS_H

#include <stdint.h>

#define MT5867_PART_FLAG_BOOT1      0x01U
#define MT5867_PART_FLAG_BOOTCHAIN  0x02U
#define MT5867_PART_FLAG_SPARSE     0x04U
#define MT5867_PART_FLAG_DUP_SCRIPT 0x08U

typedef struct {
    const char *name;
    uint32_t size_bytes;
    uint8_t  flags;
} mt5867_part_entry_t;

static const mt5867_part_entry_t mt5867_emmc_partitions[] = {
    { "mmcblk0boot1",   0x0002EBC0U, MT5867_PART_FLAG_BOOT1 | MT5867_PART_FLAG_BOOTCHAIN },
    { "vbmeta",         0x00100000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "tvcertificate",  0x00800000U, 0U },
    { "eeprom_a",       0x00100000U, 0U },
    { "MBOOT",          0x00400000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "MBOOTBAK",       0x00400000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "tvconfig",       0x02000000U, 0U },
    { "vbmeta_system",  0x00100000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "misc",           0x00100000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "recovery",       0x02900000U, 0U },
    { "boot",           0x01F00000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "optee",          0x00600000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "armfw",          0x00100000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "metadata",       0x01000000U, 0U },
    { "RTPM",           0x00100000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "dtbo",           0x00800000U, MT5867_PART_FLAG_BOOTCHAIN },
    { "linux_rootfs_a", 0x05500000U, 0U },
    { "3rd_a",          0x07800000U, 0U },
    { "tvservice",      0x0A000000U, 0U },
    { "oem",            0x00500000U, 0U },
    { "upgrade",        0x0C800000U, MT5867_PART_FLAG_DUP_SCRIPT },
    { "demura",         0x00500000U, 0U },
    { "reserve",        0x02000000U, 0U },
    { "impdata",        0x02000000U, 0U },
    { "persist",        0x00800000U, 0U },
    { "tcluserdata",    0x01800000U, 0U },
    { "tclconfig",      0x07800000U, MT5867_PART_FLAG_DUP_SCRIPT },
    { "super",          0xD7A00000U, MT5867_PART_FLAG_SPARSE },
    { "cache",          0x06400000U, MT5867_PART_FLAG_SPARSE },
    { "userdata",       0xB5600000U, MT5867_PART_FLAG_SPARSE },
};

#define MT5867_EMMC_PART_COUNT \
    (sizeof(mt5867_emmc_partitions) / sizeof(mt5867_emmc_partitions[0]))

#endif /* MT5867_PARTITIONS_H */
