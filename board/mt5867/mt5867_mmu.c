#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_drivers.h"

void mt5867_mmu_build_l1_table(uint32_t *ttb, uint32_t reloc_base,
                               uint32_t dram_base, uint32_t dram_size)
{
    uint32_t i;
    uint32_t io_start = MT5867_MMU_IO_START >> 20;
    uint32_t io_end = MT5867_MMU_IO_END >> 20;
    uint32_t ram_start = dram_base >> 20;
    uint32_t ram_end = (dram_base + dram_size - 1U) >> 20;

    for (i = 0; i < 4096U; ++i) {
        ttb[i] = 0U;
    }

    ttb[0] = (reloc_base & 0xFFF00000U) | MT5867_MMU_DESC_UNCACHED;

    for (i = io_start; i <= io_end; ++i) {
        ttb[i] = (i << 20) | MT5867_MMU_DESC_UNCACHED;
    }

    for (i = ram_start; i <= ram_end && i < 4096U; ++i) {
        ttb[i] = (i << 20) | MT5867_MMU_DESC_CACHED_WB;
    }
}

void relocate_apply_table(uint32_t rel_start, uint32_t rel_end,
                          uint32_t dynsym_addr, uint32_t link_base,
                          uint32_t load_base)
{
    uint32_t offset = load_base - link_base;
    uint32_t *entry = (uint32_t *)(uintptr_t)rel_start;
    uint32_t *end = (uint32_t *)(uintptr_t)rel_end;

    if (offset == 0U) {
        return;
    }

    while (entry < end) {
        uint32_t *target = (uint32_t *)(uintptr_t)(entry[0] + offset);
        uint32_t info = entry[1];
        uint32_t type = info & 0xFFU;

        if (type == 0x17U) { /* R_ARM_RELATIVE */
            *target += offset;
        } else if (type == 0x02U) { /* R_ARM_ABS32 */
            uint32_t sym_off = info >> 4;
            uint32_t *sym_val = (uint32_t *)(uintptr_t)(dynsym_addr + sym_off + 4U);
            *target = *sym_val + offset;
        }
        entry += 2;
    }
}
