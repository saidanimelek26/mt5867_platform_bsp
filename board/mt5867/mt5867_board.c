#include <stdint.h>
#include <stddef.h>
#include "mt5867_config.h"
#include "mt5867_mmap.h"
#include "mt5867_drivers.h"
#include "libc.h"
#include "env.h"
#include "mmc.h"
#include "shell.h"

extern uint8_t __heap_start[];
extern uint8_t __heap_end[];

typedef int (*init_fnc_t)(void);

mt5867_gd_t g_gd;
static uint32_t g_l1_ttb[4096] __attribute__((aligned(16384)));

static int stage_cpu_init(void)       { return 0; }
static int stage_env_init(void)       { env_init_defaults(); return 0; }
static int stage_console_init_f(void) { g_gd.have_console = 1U; return 0; }

static int stage_serial_init(void)
{
    g_gd.baudrate = MT5867_UART_BAUDRATE;
    return mt5867_serial_init();
}

static int stage_banner(void)
{
    g_gd.board_name = MT5867_BOARD_NAME;
    g_gd.soc_name = MT5867_SOC_NAME " / " MT5867_MARKETING_ID;
    kprintf("\n\nMT5867 BSP %s (%s)\n", MT5867_BSP_VERSION, MT5867_BOARD_NAME);
    return 0;
}

static int stage_dram_init(void)
{
    g_gd.ram_size = MT5867_SDRAM_SIZE;
    g_gd.mboot_dram_pool = MT5867_MBOOT_DRAM_POOL_SIZE;
    return 0;
}

static const init_fnc_t mt5867_init_sequence[] = {
    stage_cpu_init,
    mt5867_timer_init,
    stage_env_init,
    stage_serial_init,
    stage_console_init_f,
    stage_banner,
    stage_dram_init,
    NULL,
};

void mt5867_board_init_r(mt5867_gd_t *gd)
{
    gd->boot_ms = mt5867_timer_get_ms();
    gd->flags |= 0x1U;

    gd->heap_start = (uint32_t)(uintptr_t)__heap_start;
    gd->heap_size = (uint32_t)(uintptr_t)(__heap_end - __heap_start);
    heap_init(gd->heap_start, gd->heap_size);
    mmc_init();

    kprintf("[AT][MB][start ub][%u]\n", gd->boot_ms);
    shell_main_loop();
}

void mt5867_board_init_f(uint32_t boot_flags)
{
    const init_fnc_t *fn;

    g_gd.flags = boot_flags;
    g_gd.relocaddr = MT5867_MBOOT_TEXT_BASE;
    g_gd.irq_sp = MT5867_MBOOT_INIT_SP - MT5867_MBOOT_IRQ_STACK_SZ;
    g_gd.l1_ttb_addr = (uint32_t)(uintptr_t)&g_l1_ttb[0];

    for (fn = mt5867_init_sequence; *fn != NULL; ++fn) {
        if ((*fn)() != 0) {
            for (;;) {
                __asm__ volatile ("wfi");
            }
        }
    }

    mt5867_mmu_build_l1_table(g_l1_ttb, MT5867_MBOOT_TEXT_BASE,
                              MT5867_SDRAM_BASE, MT5867_SDRAM_SIZE);
    set_irq_stack(g_gd.irq_sp);
    mt5867_board_init_r(&g_gd);
}
