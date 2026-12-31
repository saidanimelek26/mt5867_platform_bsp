#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"

void mt5867_gic_init(void)
{
    uint32_t prio;

    mmio_write32(MT5867_GICD_BASE + GICD_CTLR_OFF, 0x00000000U);
    mmio_write32(MT5867_GICD_BASE + GICD_ICENABLER0_OFF, 0xFFFFFFFFU);
    mmio_write32(MT5867_GICD_BASE + GICD_ICENABLER1_OFF, 0xFFFFFFFFU);
    mmio_write32(MT5867_GICD_BASE + GICD_ICPENDR0_OFF, 0xFFFFFFFFU);
    mmio_write32(MT5867_GICD_BASE + GICD_ICPENDR1_OFF, 0xFFFFFFFFU);
    mmio_write32(MT5867_GICD_BASE + GICD_CTLR_OFF,
                 mmio_read32(MT5867_GICD_BASE + GICD_CTLR_OFF) | 0x1U);

    mmio_write32(MT5867_GICC_BASE + GICC_CTLR_OFF, 0x00000000U);
    mmio_write32(MT5867_GICD_BASE + GICD_ISENABLER0_OFF,
                 mmio_read32(MT5867_GICD_BASE + GICD_ISENABLER0_OFF) | 0xC0000000U);

    prio = mmio_read32(MT5867_GICD_BASE + GICD_IPRIORITYR_INIT_OFF);
    mmio_write32(MT5867_GICD_BASE + GICD_IPRIORITYR_INIT_OFF, prio & 0xFF00FFFFU);

    mmio_write32(MT5867_GICC_BASE + GICC_PMR_OFF, 0x000000F0U);
    mmio_write32(MT5867_GICC_BASE + GICC_CTLR_OFF,
                 mmio_read32(MT5867_GICC_BASE + GICC_CTLR_OFF) | 0x1U);
}
