#include <stdint.h>
#include "mt5867_drivers.h"

static uint32_t g_scl_pin;
static uint32_t g_sda_pin;
static uint32_t g_half_us = 5U;
static int      g_i2c_cfg;

static void i2c_scl(int high)
{
    if (high) {
        (void)mt5867_gpio_set_input(g_scl_pin);
    } else {
        (void)mt5867_gpio_set_output(g_scl_pin, 0);
    }
}

static void i2c_sda(int high)
{
    if (high) {
        (void)mt5867_gpio_set_input(g_sda_pin);
    } else {
        (void)mt5867_gpio_set_output(g_sda_pin, 0);
    }
}

static void i2c_delay(void)
{
    mt5867_udelay(g_half_us);
}

static void i2c_start(void)
{
    i2c_sda(1);
    i2c_scl(1);
    i2c_delay();
    i2c_sda(0);
    i2c_delay();
    i2c_scl(0);
    i2c_delay();
}

static void i2c_stop(void)
{
    i2c_sda(0);
    i2c_delay();
    i2c_scl(1);
    i2c_delay();
    i2c_sda(1);
    i2c_delay();
}

static int i2c_write_byte(uint8_t byte)
{
    int i, nack;

    for (i = 7; i >= 0; --i) {
        i2c_sda((byte >> i) & 1U);
        i2c_delay();
        i2c_scl(1);
        i2c_delay();
        i2c_scl(0);
        i2c_delay();
    }
    i2c_sda(1);
    i2c_delay();
    i2c_scl(1);
    i2c_delay();
    nack = mt5867_gpio_get_val(g_sda_pin);
    i2c_scl(0);
    i2c_delay();
    return (nack == 0) ? 0 : -1;
}

static uint8_t i2c_read_byte(int ack)
{
    uint8_t val = 0U;
    int i;

    i2c_sda(1);
    for (i = 7; i >= 0; --i) {
        i2c_delay();
        i2c_scl(1);
        i2c_delay();
        if (mt5867_gpio_get_val(g_sda_pin) > 0) {
            val |= (uint8_t)(1U << i);
        }
        i2c_scl(0);
    }
    i2c_sda(ack ? 0 : 1);
    i2c_delay();
    i2c_scl(1);
    i2c_delay();
    i2c_scl(0);
    i2c_sda(1);
    return val;
}

int mt5867_i2c_config(uint32_t scl_pin, uint32_t sda_pin, uint32_t half_period_us)
{
    if (mt5867_gpio_set_input(scl_pin) != 0 || mt5867_gpio_set_input(sda_pin) != 0) {
        return -1;
    }
    g_scl_pin = scl_pin;
    g_sda_pin = sda_pin;
    g_half_us = (half_period_us > 0U) ? half_period_us : 5U;
    g_i2c_cfg = 1;
    return 0;
}

int mt5867_i2c_probe(uint8_t addr7)
{
    int rc;
    if (!g_i2c_cfg) {
        return -1;
    }
    i2c_start();
    rc = i2c_write_byte((uint8_t)(addr7 << 1));
    i2c_stop();
    return rc;
}

int mt5867_i2c_read_reg(uint8_t addr7, uint8_t reg, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    if (!g_i2c_cfg || !buf || len == 0U) {
        return -1;
    }
    i2c_start();
    if (i2c_write_byte((uint8_t)(addr7 << 1)) != 0 || i2c_write_byte(reg) != 0) {
        i2c_stop();
        return -1;
    }
    i2c_start();
    if (i2c_write_byte((uint8_t)((addr7 << 1) | 1U)) != 0) {
        i2c_stop();
        return -1;
    }
    for (i = 0U; i < len; ++i) {
        buf[i] = i2c_read_byte((i + 1U) < len);
    }
    i2c_stop();
    return 0;
}

int mt5867_i2c_write_reg(uint8_t addr7, uint8_t reg, uint8_t val)
{
    int rc;
    if (!g_i2c_cfg) {
        return -1;
    }
    i2c_start();
    rc = i2c_write_byte((uint8_t)(addr7 << 1));
    if (rc == 0) rc = i2c_write_byte(reg);
    if (rc == 0) rc = i2c_write_byte(val);
    i2c_stop();
    return rc;
}
