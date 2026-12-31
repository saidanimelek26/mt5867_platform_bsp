#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "libc.h"

typedef struct {
    volatile uint32_t addr;
    volatile uint32_t status;
} emac_rx_desc_t;

static uint32_t g_emac_mem;
static uint32_t g_rx_idx;
static uint8_t  g_mac_addr[6] = { 0x02, 0x58, 0x67, 0x00, 0x00, 0x01 };
static int      g_emac_up;

uint32_t mt5867_emac_read32(uint32_t reg_off)
{
    uint32_t idx = reg_off >> 1;
    uint32_t lo = mmio_read32(MT5867_EMAC_BASE + (idx << 2)) & 0xFFFFU;
    uint32_t hi = mmio_read32(MT5867_EMAC_BASE + ((idx + 1U) << 2)) & 0xFFFFU;
    return lo | (hi << 16);
}

void mt5867_emac_write32(uint32_t reg_off, uint32_t val)
{
    uint32_t idx = reg_off >> 1;
    mmio_write32(MT5867_EMAC_BASE + (idx << 2), val & 0xFFFFU);
    mmio_write32(MT5867_EMAC_BASE + ((idx + 1U) << 2), val >> 16);
}

static uint32_t emac_raw_read32(uint32_t lo_off)
{
    uint32_t lo = mmio_read32(MT5867_EMAC_BASE + lo_off) & 0xFFFFU;
    uint32_t hi = mmio_read32(MT5867_EMAC_BASE + lo_off + 4U) & 0xFFFFU;
    return lo | (hi << 16);
}

static void emac_raw_write32(uint32_t lo_off, uint32_t val)
{
    mmio_write32(MT5867_EMAC_BASE + lo_off, val & 0xFFFFU);
    mmio_write32(MT5867_EMAC_BASE + lo_off + 4U, val >> 16);
}

static int emac_mdio_wait_idle(void)
{
    uint32_t timeout = 100000U;
    while ((emac_raw_read32(MT5867_EMAC_SR_LO_OFF) & MT5867_EMAC_SR_IDLE) == 0U) {
        if (--timeout == 0U) {
            return -1;
        }
    }
    return 0;
}

void mt5867_emac_mdio_enable(void)
{
    uint32_t ctl = emac_raw_read32(MT5867_EMAC_CTL_LO_OFF);
    emac_raw_write32(MT5867_EMAC_CTL_LO_OFF, ctl | MT5867_EMAC_CTL_MPE);
    emac_raw_write32(MT5867_EMAC_CFG_LO_OFF, emac_raw_read32(MT5867_EMAC_CFG_LO_OFF));
}

void mt5867_emac_set_mac_addr(uint32_t slot, const uint8_t mac[6])
{
    static const uint32_t base_offs[4] = {
        MT5867_EMAC_SA1_LO_OFF, MT5867_EMAC_SA2_LO_OFF,
        MT5867_EMAC_SA3_LO_OFF, MT5867_EMAC_SA4_LO_OFF,
    };
    uint32_t lo, hi;

    if (slot >= 4U || !mac) {
        return;
    }
    if (slot == 0U) {
        memcpy(g_mac_addr, mac, 6U);
    }

    lo = (uint32_t)mac[0] | ((uint32_t)mac[1] << 8) |
         ((uint32_t)mac[2] << 16) | ((uint32_t)mac[3] << 24);
    hi = (uint32_t)mac[4] | ((uint32_t)mac[5] << 8);
    emac_raw_write32(base_offs[slot], lo);
    emac_raw_write32(base_offs[slot] + 8U, hi);
}

void mt5867_emac_get_mac_addr(uint8_t out_mac[6])
{
    memcpy(out_mac, g_mac_addr, 6U);
}

int mt5867_emac_phy_read(uint8_t phy_addr, uint8_t reg, uint16_t *out_val)
{
    uint32_t cmd = 0x60020000U | (((uint32_t)(phy_addr & 0x1FU)) << 23) |
                   (((uint32_t)(reg & 0x1FU)) << 18);

    emac_raw_write32(MT5867_EMAC_MAN_LO_OFF, cmd);
    if (emac_mdio_wait_idle() != 0) {
        return -1;
    }
    if (out_val) {
        *out_val = (uint16_t)(emac_raw_read32(MT5867_EMAC_MAN_LO_OFF) & 0xFFFFU);
    }
    return 0;
}

int mt5867_emac_phy_write(uint8_t phy_addr, uint8_t reg, uint16_t val)
{
    uint32_t cmd = 0x50020000U | (((uint32_t)(phy_addr & 0x1FU)) << 23) |
                   (((uint32_t)(reg & 0x1FU)) << 18) | (uint32_t)val;

    emac_raw_write32(MT5867_EMAC_MAN_LO_OFF, cmd);
    return emac_mdio_wait_idle();
}

void mt5867_emac_init_regs(uint32_t rbqp_phys, const uint8_t mac[6], int loopback)
{
    uint32_t rsr;

    rsr = emac_raw_read32(MT5867_EMAC_RSR_LO_OFF);
    emac_raw_write32(MT5867_EMAC_RSR_LO_OFF, rsr | 1U);
    emac_raw_write32(MT5867_EMAC_RBQP_LO_OFF, rbqp_phys);
    emac_raw_write32(MT5867_EMAC_IER_LO_OFF, 0x0000FFFFU);
    if (mac) {
        mt5867_emac_set_mac_addr(0U, mac);
    }
    emac_raw_write32(MT5867_EMAC_EXT208_LO_OFF, 1U);
    emac_raw_write32(MT5867_EMAC_CFG_LO_OFF, 1U);
    emac_raw_write32(MT5867_EMAC_CTL_LO_OFF,
                     loopback ? (MT5867_EMAC_CTL_WES | MT5867_EMAC_CTL_MPE)
                              : MT5867_EMAC_CTL_MPE);
    emac_raw_write32(MT5867_EMAC_EXT200_LO_OFF, 0x0000F007U);
    emac_raw_write32(MT5867_EMAC_EXT200_LO_OFF, 0x0000F011U);
}

int mt5867_emac_ring_init(uint32_t mem_base, const uint8_t mac[6], int loopback)
{
    emac_rx_desc_t *descs;
    uint32_t i;

    if (mem_base == 0U) {
        return -1;
    }
    g_emac_mem = mem_base;
    g_rx_idx = 0U;
    descs = (emac_rx_desc_t *)(uintptr_t)(mem_base + MT5867_EMAC_RX_DESC_OFF);

    for (i = 0U; i < MT5867_EMAC_RX_DESC_COUNT; ++i) {
        uint32_t buf_addr = mem_base + (i * 1536U);
        if (i == MT5867_EMAC_RX_DESC_COUNT - 1U) {
            buf_addr |= MT5867_EMAC_RX_WRAP_BIT;
        }
        descs[i].addr = buf_addr;
        descs[i].status = 0U;
    }

    mt5867_emac_init_regs(mem_base + MT5867_EMAC_RX_DESC_OFF, mac, loopback);
    g_emac_up = 1;
    return 0;
}

int mt5867_emac_is_up(void)
{
    return g_emac_up;
}

int mt5867_emac_tx_submit(uint32_t buf_phys, uint32_t len)
{
    if (len == 0U || len > 2048U) {
        return -1;
    }
    emac_raw_write32(MT5867_EMAC_TAR_LO_OFF, buf_phys + MT5867_EMAC_TX_ADDR_BIAS);
    emac_raw_write32(MT5867_EMAC_TCR_LO_OFF, len);
    return 0;
}

int mt5867_emac_send(const void *frame, uint32_t len)
{
    uint32_t tx_buf;

    if (!g_emac_up || !frame || len == 0U || len > 1536U) {
        return -1;
    }
    tx_buf = g_emac_mem + MT5867_EMAC_TX_BUF_OFF;
    memcpy((void *)(uintptr_t)tx_buf, frame, len);
    if (len < 60U) {
        memset((uint8_t *)(uintptr_t)tx_buf + len, 0, 60U - len);
        len = 60U;
    }
    return mt5867_emac_tx_submit(tx_buf, len);
}

int mt5867_emac_recv(void *out_frame, uint32_t max_len)
{
    emac_rx_desc_t *descs;
    uint32_t addr, len, copy_len;

    if (!g_emac_up || !out_frame || max_len == 0U) {
        return 0;
    }

    descs = (emac_rx_desc_t *)(uintptr_t)(g_emac_mem + MT5867_EMAC_RX_DESC_OFF);
    addr = descs[g_rx_idx].addr;
    if ((addr & MT5867_EMAC_RX_OWN_BIT) == 0U) {
        return 0;
    }

    len = descs[g_rx_idx].status & MT5867_EMAC_RX_LEN_MASK;
    copy_len = (len < max_len) ? len : max_len;
    if (copy_len > 0U) {
        memcpy(out_frame, (const void *)(uintptr_t)(addr & ~3U), copy_len);
    }

    descs[g_rx_idx].status = 0U;
    descs[g_rx_idx].addr = addr & ~MT5867_EMAC_RX_OWN_BIT;
    g_rx_idx = (g_rx_idx + 1U) & (MT5867_EMAC_RX_DESC_COUNT - 1U);
    return (int)copy_len;
}

void mt5867_emac_dump(uint8_t phy_addr)
{
    uint32_t off;
    uint16_t pval = 0U;

    kprintf("EMAC0 @ 0x%08x (up=%d mem=0x%08x rx_idx=%u)\n",
            (uint32_t)MT5867_EMAC_BASE, g_emac_up, g_emac_mem, g_rx_idx);
    for (off = 0U; off < 0x20U; off += 4U) {
        kprintf("  +0x%02x: 0x%08x\n", off, mt5867_emac_read32(off));
    }
    kprintf("  PHY[%u]:", (uint32_t)phy_addr);
    if (mt5867_emac_phy_read(phy_addr, 0U, &pval) == 0) {
        kprintf(" BMCR=0x%04x", (uint32_t)pval);
    } else {
        kprintf(" TIMEOUT");
    }
    if (mt5867_emac_phy_read(phy_addr, 1U, &pval) == 0) {
        kprintf(" BMSR=0x%04x", (uint32_t)pval);
    }
    kprintf("\n");
}
