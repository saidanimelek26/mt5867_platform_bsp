#ifndef MT5867_BCB_H
#define MT5867_BCB_H

#include <stdint.h>

typedef struct __attribute__((packed)) {
    char command[32];
    char status[32];
    char recovery[768];
    char stage[32];
    char reserved[1184];
} bootloader_message_t;

int bcb_read(uint32_t lba, bootloader_message_t *msg);
int bcb_write(uint32_t lba, const bootloader_message_t *msg);
int bcb_set(uint32_t lba, const char *command, const char *recovery);
int bcb_clear(uint32_t lba);
int bcb_dump(uint32_t lba);

#endif /* MT5867_BCB_H */
