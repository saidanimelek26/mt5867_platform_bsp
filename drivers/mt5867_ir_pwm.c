#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"

#define MT5867_IR_TYPE_MSTAR_DTV    2U
#define MT5867_IR_XTAL_HZ           12000000UL
#define MT5867_BOARD_PWM_CH         2U
#define MT5867_PWM_MAX_CH           6U

#define IR_CTRL_OFF                 0x00UL
#define IR_CFG_OFF                  0x04UL
#define IR_STATUS_OFF               0x40UL
#define IR_KEY_DATA_OFF             0x50UL
#define IR_STS_FIFO_RDY             0x0001U

int mt5867_ir_read_key(uint8_t *out_key)
{
    uint16_t sts = mmio_read16(MT5867_IR_BASE + IR_STATUS_OFF);
    if ((sts & IR_STS_FIFO_RDY) == 0U) {
        return 0;
    }
    if (out_key) {
        *out_key = (uint8_t)(mmio_read16(MT5867_IR_BASE + IR_KEY_DATA_OFF) & 0xFFU);
    }
    return 1;
}

void mt5867_ir_dump(void)
{
    uint8_t key = 0U;
    int has_key = mt5867_ir_read_key(&key);

    kprintf("IR @ 0x%08x (type=%u xtal=%uHz): ctrl=0x%04x cfg=0x%04x sts=0x%04x",
            (uint32_t)MT5867_IR_BASE, MT5867_IR_TYPE_MSTAR_DTV,
            (uint32_t)MT5867_IR_XTAL_HZ,
            (uint32_t)mmio_read16(MT5867_IR_BASE + IR_CTRL_OFF),
            (uint32_t)mmio_read16(MT5867_IR_BASE + IR_CFG_OFF),
            (uint32_t)mmio_read16(MT5867_IR_BASE + IR_STATUS_OFF));
    if (has_key) {
        kprintf(" key=0x%02x", (uint32_t)key);
    }
    kprintf("\n");
}

int mt5867_pwm_config(uint32_t ch, uint16_t period, uint16_t duty)
{
    uint32_t base;

    if (ch >= MT5867_PWM_MAX_CH) {
        return -1;
    }
    base = MT5867_PWM_BASE + (ch * 0x10U);
    mmio_write16(base + 0x00U, period);
    mmio_write16(base + 0x04U, duty);
    mmio_write16(base + 0x08U, 0x0001U);
    return 0;
}

void mt5867_pwm_dump(uint32_t ch)
{
    uint32_t base;

    if (ch >= MT5867_PWM_MAX_CH) {
        ch = MT5867_BOARD_PWM_CH;
    }
    base = MT5867_PWM_BASE + (ch * 0x10U);
    kprintf("PWM[%u] @ 0x%08x: period=0x%04x duty=0x%04x ctrl=0x%04x\n",
            ch, base,
            (uint32_t)mmio_read16(base + 0x00U),
            (uint32_t)mmio_read16(base + 0x04U),
            (uint32_t)mmio_read16(base + 0x08U));
}
