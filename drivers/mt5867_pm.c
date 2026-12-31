#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"

uint16_t mt5867_str_get_flag(void)
{
    uint32_t v = mmio_read32(MT5867_STR_FLAG_REG);
    return (uint16_t)(v & 0xFFFFU);
}

int mt5867_str_check(uint32_t *out_resume_entry)
{
    uint16_t raw = mt5867_str_get_flag();
    uint32_t mode = (uint32_t)(raw & 0x000FU);
    uint32_t phys = (uint32_t)(raw & 0xFFF0U) << 16;
    uint32_t magic, entry;

    if (mode != 1U || phys < MT5867_SDRAM_BASE ||
        phys >= MT5867_SDRAM_BASE + MT5867_SDRAM_SIZE) {
        return 0;
    }

    magic = mmio_read32(phys);
    entry = mmio_read32(phys + 4U);
    if (magic == MT5867_STR_MAGIC && entry != 0U) {
        if (out_resume_entry) {
            *out_resume_entry = entry;
        }
        return 1;
    }
    return 0;
}

uint8_t mt5867_wakeup_get_src(void)
{
    return (uint8_t)(mmio_read16(MT5867_WAKEUP_SRC_REG) >> 8);
}

void mt5867_pm51_set_enable(void)
{
    uint32_t v = mmio_read32(MT5867_PM51_CTRL_REG);
    mmio_write32(MT5867_PM51_CTRL_REG, v | 0x20U);
}

void mt5867_pm51_boot(uint32_t miu_off)
{
    uint8_t v;

    v = mt5867_riu_read8(0x2E53U);
    mt5867_riu_write8(0x2E53U, (uint8_t)(v & 0xFEU));
    v = mt5867_riu_read8(0x2E53U);
    mt5867_riu_write8(0x2E53U, (uint8_t)(v & 0xEFU));

    mt5867_riu_write8(0x0E24U, 0x00U);
    mt5867_riu_write_bit(0x0E40U, 0x80U, 0);
    mt5867_riu_write_bit(0x1018U, 0x08U, 0);
    mt5867_riu_write_bit(0x2BA0U, 0x01U, 1);
    mt5867_riu_write_bit(0x1018U, 0x02U, 0);
    mt5867_riu_write_bit(0x1018U, 0x04U, 1);
    mt5867_riu_write_bit(0x1018U, 0x01U, 0);

    mt5867_riu_write16(0x100CU, 0x0000U);
    mt5867_riu_write16(0x1008U, 0x0000U);
    mt5867_riu_write16(0x100EU, 0xFFFFU);
    mt5867_riu_write16(0x100AU, 0xFFFFU);
    mt5867_riu_write16(0x2E54U, 0x829FU);
    mt5867_riu_write16(0x2B80U, (uint16_t)(miu_off >> 16));

    v = mt5867_riu_read8(0x2E53U);
    mt5867_riu_write8(0x2E53U, (uint8_t)(v | 0x01U));
    mt5867_mdelay(120U);
    v = mt5867_riu_read8(0x2E53U);
    mt5867_riu_write8(0x2E53U, (uint8_t)(v | 0x10U));
}

void mt5867_pm_dump(void)
{
    uint16_t str_raw = mt5867_str_get_flag();
    uint32_t entry = 0U;
    int str_valid = mt5867_str_check(&entry);
    uint32_t wk_flag = mmio_read32(MT5867_WAKEUP_FLAG_REG);
    uint8_t wk_src = mt5867_wakeup_get_src();

    kprintf("PM: wakeup_src=0x%02x wakeup_flag=0x%08x%s\n",
            (uint32_t)wk_src, wk_flag,
            (wk_flag == MT5867_WAKEUP_FLAG_MAGIC) ? " (MATCH)" : "");
    kprintf("STR: reg[0x%08x]=0x%04x mode=%u hdr=0x%08x valid=%d",
            (uint32_t)MT5867_STR_FLAG_REG, (uint32_t)str_raw,
            (uint32_t)(str_raw & 0xFU), (uint32_t)(str_raw & 0xFFF0U) << 16, str_valid);
    if (str_valid) {
        kprintf(" entry=0x%08x", entry);
    }
    kprintf("\n");
}
