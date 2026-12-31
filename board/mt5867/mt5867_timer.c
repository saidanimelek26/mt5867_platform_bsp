#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "libc.h"

void mt5867_timer1_init(void)
{
    uint16_t ctrl;

    mmio_write16(MT5867_PIU_TIMER_BASE + PIU_TIMER1_MAX_LO_OFF, 0xFFFFU);
    mmio_write16(MT5867_PIU_TIMER_BASE + PIU_TIMER1_MAX_HI_OFF, 0xFFFFU);
    mmio_write16(MT5867_PIU_TIMER_BASE + PIU_TIMER1_CTRL_OFF,   0x0000U);
    ctrl = mmio_read16(MT5867_PIU_TIMER_BASE + PIU_TIMER1_CTRL_OFF);
    mmio_write16(MT5867_PIU_TIMER_BASE + PIU_TIMER1_CTRL_OFF, (uint16_t)(ctrl | 0x0001U));
}

int mt5867_timer_init(void)
{
    mmio_write16(MT5867_PIU_TIMER_BASE + PIU_TIMER0_CTRL_OFF,   0x0001U);
    mmio_write32(MT5867_PIU_TIMER_BASE + PIU_TIMER0_MAX_LO_OFF, 0x0000FFFFU);
    mmio_write32(MT5867_PIU_TIMER_BASE + PIU_TIMER0_MAX_HI_OFF, 0x0000FFFFU);
    mt5867_timer1_init();
    return 0;
}

uint32_t mt5867_timer0_ticks(void)
{
    uint32_t lo = (uint32_t)mmio_read16(MT5867_PIU_TIMER_BASE + PIU_TIMER0_CAP_LO16_OFF);
    uint32_t hi = (uint32_t)mmio_read16(MT5867_PIU_TIMER_BASE + PIU_TIMER0_CAP_HI16_OFF);
    return lo | (hi << 16);
}

uint32_t mt5867_timer_get_ticks(void)
{
    uint32_t lo = (uint32_t)mmio_read16(MT5867_PIU_TIMER_BASE + PIU_TIMER1_CAP_LO16_OFF);
    uint32_t hi = (uint32_t)mmio_read16(MT5867_PIU_TIMER_BASE + PIU_TIMER1_CAP_HI16_OFF);
    return lo | (hi << 16);
}

uint32_t mt5867_timer_get_ms(void)
{
    return mt5867_timer_get_ticks() / MT5867_TICKS_PER_MS;
}

void mt5867_udelay(uint32_t usec)
{
    uint32_t target = (usec > (0xFFFFFFFFU / MT5867_TICKS_PER_US))
                          ? 0xFFFFFFFFU
                          : (usec * MT5867_TICKS_PER_US);
    uint32_t last = mt5867_timer0_ticks();
    uint32_t elapsed = 0U;

    while (elapsed < target) {
        uint32_t now = mt5867_timer0_ticks();
        if (now >= last) {
            elapsed += (now - last);
        } else {
            elapsed += (0xFFFFFFFFU - last) + now + 1U;
        }
        last = now;
    }
}

void mt5867_mdelay(uint32_t msec)
{
    while (msec-- > 0U) {
        mt5867_udelay(1000U);
    }
}

void mt5867_wdt_enable(uint32_t timeout_sec)
{
    uint32_t ticks = timeout_sec * (uint32_t)MT5867_ARCH_CLOCK_HZ;
    mt5867_riu_write16(MT5867_WDT_MAX_LO_RIU, (uint16_t)(ticks & 0xFFFFU));
    mt5867_riu_write16(MT5867_WDT_MAX_HI_RIU, (uint16_t)(ticks >> 16));
}

void mt5867_wdt_disable(void)
{
    mt5867_riu_write16(MT5867_WDT_MAX_LO_RIU, 0x0000U);
    mt5867_riu_write16(MT5867_WDT_MAX_HI_RIU, 0x0000U);
}

void mt5867_wdt_kick(void)
{
    mt5867_riu_write8(MT5867_WDT_CLR_RIU, 0x01U);
}

int mt5867_wdt_is_enabled(void)
{
    return mt5867_wdt_get_raw_ticks() != 0U;
}

int mt5867_wdt_reset_flag(void)
{
    return (mt5867_riu_read8(MT5867_WDT_STS_RIU) & 0x01U) != 0U;
}

void mt5867_wdt_clear_flag(void)
{
    mt5867_riu_write8(MT5867_WDT_STS_RIU, 0x01U);
}

uint32_t mt5867_wdt_get_raw_ticks(void)
{
    uint32_t lo = (uint32_t)mt5867_riu_read16(MT5867_WDT_MAX_LO_RIU);
    uint32_t hi = (uint32_t)mt5867_riu_read16(MT5867_WDT_MAX_HI_RIU);
    return lo | (hi << 16);
}

void mt5867_sw_reset(void)
{
    mt5867_riu_write8(MT5867_RIU_SW_RESET_OFF, MT5867_RIU_SW_RESET_VAL);
    for (;;) {
        __asm__ volatile ("wfi");
    }
}
