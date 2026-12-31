#include <stdint.h>
#include <stddef.h>
#include "mt5867_mmap.h"
#include "mt5867_mmap_table.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "env.h"
#include "libc.h"

static const mt5867_mmap_entry_t g_mmap_table[] = {
    { "MI_PM51_VAR_MEM",         0x00000000UL, 0x00001000UL },
    { "MI_NAND_SBOOT",           0x00001000UL, 0x0000A000UL },
    { "MI_PM51_MEM",             0x00010000UL, 0x00010000UL },
    { "MI_TEE_LOADER",           0x00020000UL, 0x00020000UL },
    { "MI_MENULOAD_BUF",         0x00040000UL, 0x00020000UL },
    { "MI_MCU_DS",               0x00060000UL, 0x00120000UL },
    { "MI_GE_VQCMD_BUF",         0x00180000UL, 0x00080000UL },
    { "MI_KERNEL_POOL1",         0x00200000UL, 0x20600000UL },
    { "MI_MBOOT_MEM_USAGE",      0x07400000UL, 0x02400000UL },
    { "MI_DISP_PHOTO_BUF",       0x0A400000UL, 0x01000000UL },
    { "EMAC_MEM",                0x20800000UL, 0x00100000UL },
    { "KERNEL_RAMOOPS_MEM",      0x20900000UL, 0x00001000UL },
    { "MI_BOOTLOGO_BUF",         0x226FD000UL, 0x00400000UL },
    { "E_MMAP_ID_OPTEE_MEM_EXT", 0x22D00000UL, 0x00200000UL },
    { "E_MMAP_ID_ARMFW_MEM",     0x3E300000UL, 0x00040000UL },
    { "E_MMAP_ID_OPTEE_MEM",     0x3E400000UL, 0x01462000UL },
    { "E_MMAP_ID_HW_AES_BUF",    0x3F900000UL, 0x00200000UL },
    { "E_MMAP_ID_OPTEE_MEM_SHM", 0x3FB00000UL, 0x00500000UL },
};

const mt5867_mmap_entry_t *mt5867_mmap_find(const char *name)
{
    size_t i;

    if (!name) {
        return NULL;
    }
    for (i = 0U; i < sizeof(g_mmap_table) / sizeof(g_mmap_table[0]); ++i) {
        if (strcmp(g_mmap_table[i].name, name) == 0) {
            return &g_mmap_table[i];
        }
    }
    return NULL;
}

void mt5867_mmap_dump(void)
{
    size_t i;

    kprintf("MMAP_MI table (%u regions, MIU0 base=0x%08x):\n",
            (uint32_t)(sizeof(g_mmap_table) / sizeof(g_mmap_table[0])),
            (uint32_t)MT5867_SDRAM_BASE);
    for (i = 0U; i < sizeof(g_mmap_table) / sizeof(g_mmap_table[0]); ++i) {
        const mt5867_mmap_entry_t *e = &g_mmap_table[i];
        kprintf("  %-24s off=0x%08x phys=0x%08x len=0x%08x\n",
                e->name, e->miu_off, (uint32_t)MT5867_SDRAM_BASE + e->miu_off, e->size);
    }
}

int mt5867_mmap_export_env(const char *name)
{
    const mt5867_mmap_entry_t *e = mt5867_mmap_find(name);
    char k_adr[48], k_len[48], v_adr[16], v_len[16];

    if (!e) {
        return -1;
    }
    ksnprintf(k_adr, sizeof(k_adr), "%s_ADR", e->name);
    ksnprintf(k_len, sizeof(k_len), "%s_LEN", e->name);
    ksnprintf(v_adr, sizeof(v_adr), "0x%08x", (uint32_t)MT5867_SDRAM_BASE + e->miu_off);
    ksnprintf(v_len, sizeof(v_len), "0x%08x", e->size);
    if (env_set(k_adr, v_adr) != 0 || env_set(k_len, v_len) != 0) {
        return -1;
    }
    kprintf("%s=%s %s=%s\n", k_adr, v_adr, k_len, v_len);
    return 0;
}

void mt5867_miu_dump(void)
{
    kprintf("MIU0 @ 0x%08x: +00=0x%04x +04=0x%04x +08=0x%04x +78=0x%04x\n",
            (uint32_t)MT5867_MIU0_BASE,
            (uint32_t)mmio_read16(MT5867_MIU0_BASE + 0x00U),
            (uint32_t)mmio_read16(MT5867_MIU0_BASE + 0x04U),
            (uint32_t)mmio_read16(MT5867_MIU0_BASE + 0x08U),
            (uint32_t)mmio_read16(MT5867_MIU0_BASE + 0x78U));
    kprintf("MIU_FLUSH @ 0x%08x: ctl(+14)=0x%04x sts(+40)=0x%04x\n",
            (uint32_t)MT5867_MIU_FLUSH_BASE,
            (uint32_t)mmio_read16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_CTL_OFF),
            (uint32_t)mmio_read16(MT5867_MIU_FLUSH_BASE + MT5867_MIU_FLUSH_STS_OFF));
}
