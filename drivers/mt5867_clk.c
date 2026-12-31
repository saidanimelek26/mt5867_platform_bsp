#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"

void mt5867_miu_flush_pipe(void)
{
    uint32_t limit = 100000U;
    uint16_t v;

    v = mmio_read16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_CTL_OFF);
    mmio_write16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_CTL_OFF, (uint16_t)(v & 0xFFFEU));
    v = mmio_read16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_CTL_OFF);
    mmio_write16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_CTL_OFF, (uint16_t)(v | 0x0001U));

    while ((mmio_read16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_STS_OFF) &
            MT5867_MIU_FLUSH_DONE_BIT) == 0U) {
        if (--limit == 0U) {
            break;
        }
    }

    v = mmio_read16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_CTL_OFF);
    mmio_write16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_CTL_OFF, (uint16_t)(v & 0xFFFEU));
}

void mt5867_dma_sync_to_dev(uint32_t addr, uint32_t len)
{
    if (len > 0U) {
        dcache_clean_range(addr, addr + len);
    }
    mt5867_miu_flush_pipe();
}

void mt5867_dma_sync_from_dev(uint32_t addr, uint32_t len)
{
    if (len > 0U) {
        dcache_inv_range(addr, addr + len);
    }
    mt5867_miu_flush_pipe();
}

uint16_t mt5867_get_chip_id(void)
{
    return mt5867_riu_read16(MT5867_PM_TOP_CHIP_ID_RIU);
}

uint8_t mt5867_get_chip_ver(void)
{
    return (uint8_t)(mt5867_riu_read16(MT5867_PM_TOP_CHIP_REV_RIU) & 0xFFU);
}

uint8_t mt5867_get_chip_rev(void)
{
    return (uint8_t)(mt5867_riu_read16(MT5867_PM_TOP_CHIP_REV_RIU) >> 8);
}

void mt5867_clk_dump(void)
{
    kprintf("ChipID=0x%04x ver=0x%02x rev=0x%02x\n",
            (uint32_t)mt5867_get_chip_id(),
            (uint32_t)mt5867_get_chip_ver(),
            (uint32_t)mt5867_get_chip_rev());
    kprintf("CLKGEN  @ 0x%08x: +00=0x%04x +04=0x%04x +c8=0x%04x\n",
            (uint32_t)MT5867_CLKGEN_BASE,
            (uint32_t)mmio_read16(MT5867_CLKGEN_BASE + 0x00U),
            (uint32_t)mmio_read16(MT5867_CLKGEN_BASE + 0x04U),
            (uint32_t)mmio_read16(MT5867_CLKGEN_BASE + 0xC8U));
    kprintf("CHIPTOP @ 0x%08x: +00=0x%04x +10=0x%04x +50=0x%04x\n",
            (uint32_t)MT5867_CHIPTOP_BASE,
            (uint32_t)mmio_read16(MT5867_CHIPTOP_BASE + 0x00U),
            (uint32_t)mmio_read16(MT5867_CHIPTOP_BASE + 0x10U),
            (uint32_t)mmio_read16(MT5867_CHIPTOP_BASE + 0x50U));
}

void mt5867_emac_ephy_hw_init(void)
{
    mt5867_riu_write8(0x10213AU, 0x00U);
    mt5867_riu_write8(0x10213BU, 0x01U);
    mt5867_riu_write8(0x0033B4U, 0x02U);
    mt5867_riu_write8(0x00334FU, 0x02U);
    mt5867_riu_write8(0x003351U, 0x01U);
    mt5867_riu_write8(0x003377U, 0x18U);
    mt5867_riu_write8(0x003272U, 0xA0U);
    mt5867_riu_write8(0x0033FCU, 0x00U);
}
