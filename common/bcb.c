#include "bcb.h"
#include "mmc.h"
#include "libc.h"
#include "mt5867_drivers.h"

int bcb_read(uint32_t lba, bootloader_message_t *msg)
{
    if (!msg) return -1;
    return mmc_read(lba, sizeof(bootloader_message_t) / MMC_BLOCK_SIZE, msg);
}

int bcb_write(uint32_t lba, const bootloader_message_t *msg)
{
    if (!msg) return -1;
    return mmc_write(lba, sizeof(bootloader_message_t) / MMC_BLOCK_SIZE, msg);
}

int bcb_set(uint32_t lba, const char *command, const char *recovery)
{
    bootloader_message_t msg;
    memset(&msg, 0, sizeof(msg));
    if (command) {
        strncpy(msg.command, command, sizeof(msg.command) - 1U);
    }
    if (recovery) {
        strncpy(msg.recovery, recovery, sizeof(msg.recovery) - 1U);
    }
    return bcb_write(lba, &msg);
}

int bcb_clear(uint32_t lba)
{
    bootloader_message_t msg;
    memset(&msg, 0, sizeof(msg));
    return bcb_write(lba, &msg);
}

int bcb_dump(uint32_t lba)
{
    bootloader_message_t msg;
    if (bcb_read(lba, &msg) != 0) {
        kprintf("BCB read failed @ lba=%u\n", lba);
        return -1;
    }
    msg.command[sizeof(msg.command) - 1U] = '\0';
    msg.status[sizeof(msg.status) - 1U] = '\0';
    msg.recovery[63] = '\0';
    kprintf("BCB @ lba=%u cmd='%s' status='%s' recovery='%s'\n",
            lba, msg.command, msg.status, msg.recovery);
    return 0;
}
