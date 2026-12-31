#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "libc.h"

#define PHY_REG_BMCR    0U
#define PHY_REG_BMSR    1U
#define PHY_REG_ANAR    4U
#define PHY_REG_ANLPAR  5U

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

int mt5867_emac_phy_autoneg(uint8_t phy_addr, uint32_t *speed_mbps, int *full_duplex)
{
    uint16_t bmsr = 0U, anar = 0U, anlpar = 0U, common;
    uint32_t polls, spd;
    int fd;
    uint32_t cfg;

    mt5867_emac_mdio_enable();
    if (mt5867_emac_phy_write(phy_addr, PHY_REG_BMCR, 0x1000U) != 0) {
        return -1;
    }

    for (polls = 0U; polls < 2000U; ++polls) {
        if (mt5867_emac_phy_read(phy_addr, PHY_REG_BMSR, &bmsr) != 0) {
            return -1;
        }
        if ((bmsr & 0x0024U) == 0x0024U) {
            break;
        }
        mt5867_udelay(50U);
    }
    if ((bmsr & 0x0020U) == 0U) {
        return -2;
    }

    (void)mt5867_emac_phy_read(phy_addr, PHY_REG_ANAR, &anar);
    (void)mt5867_emac_phy_read(phy_addr, PHY_REG_ANLPAR, &anlpar);
    common = (uint16_t)(anar & anlpar);

    if (common & 0x0100U) {
        spd = 100U;
        fd = 1;
    } else if (common & 0x0080U) {
        spd = 100U;
        fd = 0;
    } else if (common & 0x0040U) {
        spd = 10U;
        fd = 1;
    } else {
        spd = 10U;
        fd = 0;
    }

    cfg = emac_raw_read32(MT5867_EMAC_CFG_LO_OFF) & ~0x03U;
    if (spd == 100U) cfg |= 0x01U;
    if (fd) cfg |= 0x02U;
    emac_raw_write32(MT5867_EMAC_CFG_LO_OFF, cfg);

    if (speed_mbps) *speed_mbps = spd;
    if (full_duplex) *full_duplex = fd;
    return 0;
}

void mt5867_emac_init_regs(uint32_t rbqp_phys, const uint8_t mac[6], int loopback)
{
    uint32_t rsr;

    mt5867_emac_ephy_hw_init();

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

    mt5867_dma_sync_to_dev(mem_base + MT5867_EMAC_RX_DESC_OFF,
                           MT5867_EMAC_RX_DESC_COUNT * (uint32_t)sizeof(emac_rx_desc_t));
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
    mt5867_dma_sync_to_dev(buf_phys, len);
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
    uint32_t desc_addr, addr, buf_addr, len, copy_len;

    if (!g_emac_up || !out_frame || max_len == 0U) {
        return 0;
    }

    descs = (emac_rx_desc_t *)(uintptr_t)(g_emac_mem + MT5867_EMAC_RX_DESC_OFF);
    desc_addr = (uint32_t)(uintptr_t)&descs[g_rx_idx];
    mt5867_dma_sync_from_dev(desc_addr, (uint32_t)sizeof(emac_rx_desc_t));

    addr = descs[g_rx_idx].addr;
    if ((addr & MT5867_EMAC_RX_OWN_BIT) == 0U) {
        return 0;
    }

    len = descs[g_rx_idx].status & MT5867_EMAC_RX_LEN_MASK;
    buf_addr = addr & ~3U;
    copy_len = (len < max_len) ? len : max_len;
    if (copy_len > 0U) {
        mt5867_dma_sync_from_dev(buf_addr, copy_len);
        memcpy(out_frame, (const void *)(uintptr_t)buf_addr, copy_len);
    }

    descs[g_rx_idx].status = 0U;
    descs[g_rx_idx].addr = addr & ~MT5867_EMAC_RX_OWN_BIT;
    mt5867_dma_sync_to_dev(desc_addr, (uint32_t)sizeof(emac_rx_desc_t));
    g_rx_idx = (g_rx_idx + 1U) & (MT5867_EMAC_RX_DESC_COUNT - 1U);
    return (int)copy_len;
}

int mt5867_emac_bist(uint32_t count)
{
    uint8_t tx_pkt[64];
    uint8_t rx_pkt[64];
    uint8_t mac[6];
    uint32_t base = g_emac_up ? g_emac_mem : (uint32_t)MT5867_EMAC_MEM_PHYS;
    uint32_t i, j, pass = 0U;

    if (count == 0U) {
        count = 4U;
    }
    mt5867_emac_get_mac_addr(mac);
    if (mt5867_emac_ring_init(base, mac, 1) != 0) {
        return -1;
    }

    for (i = 0U; i < count; ++i) {
        uint32_t polls;
        int got = 0;

        memcpy(tx_pkt, mac, 6U);
        memcpy(tx_pkt + 6U, mac, 6U);
        tx_pkt[12] = 0x88U;
        tx_pkt[13] = 0xB5U;
        for (j = 14U; j < sizeof(tx_pkt); ++j) {
            tx_pkt[j] = (uint8_t)((i * 31U + j) & 0xFFU);
        }

        if (mt5867_emac_send(tx_pkt, sizeof(tx_pkt)) != 0) {
            break;
        }
        for (polls = 0U; polls < 2000U; ++polls) {
            int n = mt5867_emac_recv(rx_pkt, sizeof(rx_pkt));
            if (n == (int)sizeof(tx_pkt) && memcmp(tx_pkt, rx_pkt, sizeof(tx_pkt)) == 0) {
                got = 1;
                pass++;
                break;
            }
            mt5867_udelay(10U);
        }
        if (!got) {
            break;
        }
    }

    (void)mt5867_emac_ring_init(base, mac, 0);
    kprintf("EMAC0 BIST: %u/%u loopback frames ok\n", pass, count);
    return (pass == count) ? 0 : -1;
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
    if (mt5867_emac_phy_read(phy_addr, PHY_REG_BMCR, &pval) == 0) {
        kprintf(" BMCR=0x%04x", (uint32_t)pval);
    } else {
        kprintf(" TIMEOUT");
    }
    if (mt5867_emac_phy_read(phy_addr, PHY_REG_BMSR, &pval) == 0) {
        kprintf(" BMSR=0x%04x", (uint32_t)pval);
    }
    kprintf("\n");
}

void mt5867_emac_dump_full(uint8_t phy_addr)
{
    uint32_t off;
    uint8_t reg;

    kprintf("EMAC0 MAC regs [0x00..0x11c]:\n");
    for (off = 0U; off < MT5867_EMAC_REG_DUMP_END; off += 16U) {
        kprintf("  +0x%03x: %08x %08x %08x %08x\n",
                off,
                mt5867_emac_read32(off),
                mt5867_emac_read32(off + 4U),
                mt5867_emac_read32(off + 8U),
                mt5867_emac_read32(off + 12U));
    }
    kprintf("EMAC0 PHY[%u] regs [0..31]:\n", (uint32_t)phy_addr);
    for (reg = 0U; reg < MT5867_EMAC_PHY_REG_COUNT; reg = (uint8_t)(reg + 8U)) {
        uint8_t k;
        kprintf("  [%02u..%02u]:", (uint32_t)reg, (uint32_t)(reg + 7U));
        for (k = 0U; k < 8U; ++k) {
            uint16_t v = 0xFFFFU;
            (void)mt5867_emac_phy_read(phy_addr, (uint8_t)(reg + k), &v);
            kprintf(" %04x", (uint32_t)v);
        }
        kprintf("\n");
    }
}
