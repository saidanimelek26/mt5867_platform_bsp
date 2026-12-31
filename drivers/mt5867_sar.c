#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"

uint8_t mt5867_sar_get_adc(uint32_t ch)
{
    uint8_t en_mask;
    uint16_t raw;

    if (ch >= MT5867_SAR_MAX_CHANNELS) {
        return 0xFFU;
    }

    en_mask = mmio_read8(MT5867_SAR_BASE + MT5867_SAR_EN_MASK_OFF);
    if ((en_mask & (uint8_t)(1U << ch)) == 0U) {
        return 0xFFU;
    }

    mmio_write8(MT5867_SAR_BASE + MT5867_SAR_TRIG_OFF,
                (uint8_t)(mmio_read8(MT5867_SAR_BASE + MT5867_SAR_TRIG_OFF) | 0x40U));

    raw = mt5867_riu_read16(MT5867_SAR_CH_BASE_RIU + (ch * 2U));
    return (uint8_t)((raw & 0x03FFU) >> 2);
}
