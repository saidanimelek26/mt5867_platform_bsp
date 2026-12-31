#ifndef MT5867_CONFIG_H
#define MT5867_CONFIG_H

#include "mt5867_mmap.h"

#define CONFIG_ARMV7                    1
#define CONFIG_MT5867                   1
#define CONFIG_MT9221                   1
#define CONFIG_SYS_TEXT_BASE            MT5867_MBOOT_TEXT_BASE
#define CONFIG_SYS_SDRAM_BASE           MT5867_SDRAM_BASE
#define CONFIG_SYS_INIT_SP_ADDR         MT5867_MBOOT_INIT_SP
#define CONFIG_SYS_MALLOC_LEN           MT5867_MBOOT_MALLOC_LEN
#define CONFIG_SYS_BAUDRATE             MT5867_UART_BAUDRATE
#define CONFIG_SYS_HZ                   1000UL
#define CONFIG_ENV_SIZE                 0x10000U
#define CONFIG_HEAP_SIZE                0x00100000U
#define CONFIG_CMD_MAXARGS              20
#define CONFIG_SYS_CBSIZE               512U
#define CONFIG_SHELL_HISTORY_LEN        8U
#define CONFIG_BOOTDELAY_DEFAULT        0

#endif /* MT5867_CONFIG_H */
