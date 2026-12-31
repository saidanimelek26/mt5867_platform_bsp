#ifndef MT5867_RIU_H
#define MT5867_RIU_H

#include <stdint.h>
#include "mt5867_mmap.h"

static inline uint32_t mmio_read32(uint32_t addr)
{
    return *(volatile uint32_t *)addr;
}

static inline void mmio_write32(uint32_t addr, uint32_t val)
{
    *(volatile uint32_t *)addr = val;
}

static inline uint16_t mmio_read16(uint32_t addr)
{
    return *(volatile uint16_t *)addr;
}

static inline void mmio_write16(uint32_t addr, uint16_t val)
{
    *(volatile uint16_t *)addr = val;
}

static inline uint8_t mmio_read8(uint32_t addr)
{
    return *(volatile uint8_t *)addr;
}

static inline void mmio_write8(uint32_t addr, uint8_t val)
{
    *(volatile uint8_t *)addr = val;
}

static inline uintptr_t mt5867_riu8_addr(uint32_t riu_byte_off)
{
    return (uintptr_t)(MT5867_RIU_BASE + (riu_byte_off << 1) - (riu_byte_off & 1U));
}

static inline uintptr_t mt5867_riu16_addr(uint32_t riu_byte_off)
{
    return (uintptr_t)(MT5867_RIU_BASE + ((riu_byte_off & ~1U) << 1));
}

static inline uint8_t mt5867_riu_read8(uint32_t riu_byte_off)
{
    return *(volatile uint8_t *)mt5867_riu8_addr(riu_byte_off);
}

static inline void mt5867_riu_write8(uint32_t riu_byte_off, uint8_t val)
{
    *(volatile uint8_t *)mt5867_riu8_addr(riu_byte_off) = val;
}

static inline uint16_t mt5867_riu_read16(uint32_t riu_byte_off)
{
    return *(volatile uint16_t *)mt5867_riu16_addr(riu_byte_off);
}

static inline void mt5867_riu_write16(uint32_t riu_byte_off, uint16_t val)
{
    *(volatile uint16_t *)mt5867_riu16_addr(riu_byte_off) = val;
}

static inline void mt5867_riu_write_bit(uint32_t riu_byte_off, uint8_t mask, int set)
{
    uint8_t v = mt5867_riu_read8(riu_byte_off);
    if (set) {
        v |= mask;
    } else {
        v &= (uint8_t)(~mask);
    }
    mt5867_riu_write8(riu_byte_off, v);
}

static inline void mt5867_riu_write_bit_idx(uint32_t riu_byte_off, uint32_t bit, int set)
{
    if (bit > 15U) {
        return;
    }
    if (bit >= 8U) {
        mt5867_riu_write_bit(riu_byte_off + 1U, (uint8_t)(1U << (bit - 8U)), set);
    } else {
        mt5867_riu_write_bit(riu_byte_off, (uint8_t)(1U << bit), set);
    }
}

#endif /* MT5867_RIU_H */
