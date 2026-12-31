#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "libc.h"

#define FCIE_POLL_LIMIT     200000U
#define FCIE_MAX_BURST_BLKS 2048U

typedef struct {
    uint32_t ocr;
    uint32_t rca;
    uint32_t cid[4];
    uint32_t csd[4];
    uint8_t  ext_csd[512];
    uint32_t total_blocks;
    uint16_t sd_mode;
    uint8_t  bus_width;
    uint8_t  part_config;
    uint8_t  clk_param;
    int      ext_csd_valid;
    int      high_cap;
    int      ready;
} fcie_card_t;

static fcie_card_t g_card;

static inline uint16_t fcie_r16(uint32_t off)
{
    return mmio_read16(MT5867_FCIE_BASE + off);
}

static inline void fcie_w16(uint32_t off, uint16_t val)
{
    mmio_write16(MT5867_FCIE_BASE + off, val);
}

static inline uint16_t pll_r16(uint32_t off)
{
    return mmio_read16(MT5867_EMMC_PLL_BASE + off);
}

static inline void pll_w16(uint32_t off, uint16_t val)
{
    mmio_write16(MT5867_EMMC_PLL_BASE + off, val);
}

uint16_t mt5867_fcie_read_reg(uint32_t off)
{
    if (off > MT5867_FCIE_MAX_REG_OFF || (off & 3U) != 0U) {
        return 0xFFFFU;
    }
    return fcie_r16(off);
}

void mt5867_fcie_mask_ctrl_bits(void)
{
    fcie_w16(MT5867_FCIE_MMA_PRI_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_MMA_PRI_OFF) & 0xFFF3U));
}

void mt5867_fcie_set_mode_bits(int enable)
{
    uint16_t mode = fcie_r16(MT5867_FCIE_SD_MODE_OFF);
    uint16_t cfg = fcie_r16(MT5867_FCIE_FUNC_CTL_OFF);

    if (enable) {
        fcie_w16(MT5867_FCIE_SD_MODE_OFF, (uint16_t)(mode | 0x0001U));
        fcie_w16(MT5867_FCIE_FUNC_CTL_OFF, (uint16_t)(cfg | 0x1000U));
    } else {
        fcie_w16(MT5867_FCIE_SD_MODE_OFF, (uint16_t)(mode & 0xFFFEU));
        fcie_w16(MT5867_FCIE_FUNC_CTL_OFF, (uint16_t)(cfg & 0xEFFFU));
    }
}

void mt5867_fcie_pads_switch_bypass(void)
{
    mmio_write16(MT5867_CHIPTOP_EMMC_MUX0, (uint16_t)(mmio_read16(MT5867_CHIPTOP_EMMC_MUX0) & 0x7FFFU));
    mmio_write16(MT5867_CHIPTOP_EMMC_MUX1, (uint16_t)(mmio_read16(MT5867_CHIPTOP_EMMC_MUX1) | 0x0040U));

    pll_w16(0x000CU, 0xFFFFU);
    fcie_w16(MT5867_FCIE_DDR_MODE_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_DDR_MODE_OFF) & 0x8A71U));

    pll_w16(0x0024U, (uint16_t)(pll_r16(0x0024U) & 0xFFFEU));
    pll_w16(0x0068U, (uint16_t)(pll_r16(0x0068U) & 0xFBCFU));
    pll_w16(0x0070U, (uint16_t)(pll_r16(0x0070U) & 0xFCFFU));
    pll_w16(0x0080U, (uint16_t)(pll_r16(0x0080U) & 0xF9FFU));
    pll_w16(0x018CU, (uint16_t)(pll_r16(0x018CU) & 0xFFFEU));
    pll_w16(0x01A0U, (uint16_t)(pll_r16(0x01A0U) & 0xFFFCU));
    pll_w16(0x01A4U, (uint16_t)(pll_r16(0x01A4U) & 0xFF07U));
    pll_w16(0x01A8U, (uint16_t)(pll_r16(0x01A8U) & 0xFFFCU));
    pll_w16(0x01ACU, 0x0000U);
    pll_w16(0x01B4U, (uint16_t)(pll_r16(0x01B4U) & 0xFFFEU));
    pll_w16(0x01C0U, (uint16_t)(pll_r16(0x01C0U) & 0xF2FFU));
    pll_w16(0x01FCU, (uint16_t)(pll_r16(0x01FCU) & 0xF0F1U));

    fcie_w16(MT5867_FCIE_DDR_MODE_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_DDR_MODE_OFF) | 0x6400U));
    pll_w16(0x0068U, (uint16_t)(pll_r16(0x0068U) | 0x0400U));
    pll_w16(0x01C4U, 0xFFFFU);
    pll_w16(0x01CCU, 0xFFFFU);
}

void mt5867_fcie_clock_setting(uint8_t clk_param)
{
    uint16_t v;

    fcie_w16(MT5867_FCIE_SD_MODE_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_SD_MODE_OFF) & 0xFFFEU));

    mmio_write16(MT5867_CLKGEN_FCIE_REG, (uint16_t)(mmio_read16(MT5867_CLKGEN_FCIE_REG) & 0xFF7FU));
    mmio_write16(MT5867_CLKGEN_FCIE_GATE_REG, (uint16_t)(mmio_read16(MT5867_CLKGEN_FCIE_GATE_REG) | 0x0100U));

    v = mmio_read16(MT5867_CLKGEN_FCIE_REG);
    if ((v & 0x0300U) != 0x0100U) {
        v = (uint16_t)((v & 0xFCFFU) | 0x0100U);
        mmio_write16(MT5867_CLKGEN_FCIE_REG, v);
    }

    mmio_write16(MT5867_CLKGEN_FCIE_REG, (uint16_t)(mmio_read16(MT5867_CLKGEN_FCIE_REG) & 0xFFBFU));
    mt5867_udelay(7U);

    v = (uint16_t)((mmio_read16(MT5867_CLKGEN_FCIE_REG) & 0xFFC0U) | ((uint16_t)(clk_param & 0x0FU) << 2));
    mmio_write16(MT5867_CLKGEN_FCIE_REG, v);
    mmio_write16(MT5867_CLKGEN_FCIE_REG, (uint16_t)(v | 0x0040U));
    g_card.clk_param = clk_param;
}

void mt5867_fcie_platform_init(void)
{
    if ((pll_r16(0x0068U) & 0x0001U) == 0U) {
        pll_w16(0x0068U, (uint16_t)(pll_r16(0x0068U) | 0x0001U));
        pll_w16(0x0068U, (uint16_t)(pll_r16(0x0068U) | 0x0004U));
        pll_w16(0x0114U, (uint16_t)((pll_r16(0x0114U) & 0xF000U) | 0x00FFU));
    }
    mt5867_fcie_pads_switch_bypass();
    mt5867_fcie_clock_setting(0x0DU); /* 300 kHz identification clock */
}

void mt5867_fcie_clear_events(void)
{
    uint32_t t = 1000U;
    while (t-- > 0U) {
        fcie_w16(MT5867_FCIE_EVENT_OFF, FCIE_EVT_ALL_CLR);
        if ((fcie_r16(MT5867_FCIE_EVENT_OFF) & FCIE_EVT_ALL_CLR) == 0U) {
            break;
        }
        fcie_w16(MT5867_FCIE_EVENT_OFF, 0x0000U);
    }
    fcie_w16(MT5867_FCIE_SD_STS_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_SD_STS_OFF) & FCIE_SD_STS_ERR_MASK));
}

static int fcie_wait_d0_high(uint32_t timeout_us)
{
    uint32_t i;

    fcie_w16(MT5867_FCIE_SD_MODE_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_SD_MODE_OFF) | 0x0001U));
    for (i = 0U; i < timeout_us; ++i) {
        uint16_t s0 = fcie_r16(MT5867_FCIE_SD_STS_OFF);
        uint16_t s1;
        if ((s0 & FCIE_SD_STS_CARD_BUSY) == 0U) {
            mt5867_udelay(1U);
            s1 = fcie_r16(MT5867_FCIE_SD_STS_OFF);
            if ((s1 & FCIE_SD_STS_CARD_BUSY) == 0U) {
                return 0;
            }
        }
        mt5867_udelay(1U);
    }
    return -6;
}

static int fcie_wait_event(uint16_t mask)
{
    uint32_t t = FCIE_POLL_LIMIT;
    while (t-- > 0U) {
        uint16_t ev = fcie_r16(MT5867_FCIE_EVENT_OFF);
        if ((ev & mask) == mask &&
            (fcie_r16(MT5867_FCIE_SD_CTL_OFF) & FCIE_SD_CTL_BUSY_BIT) == 0U) {
            return 0;
        }
        if (ev & FCIE_EVT_ERR_STS) {
            return -2;
        }
    }
    return -1;
}

int mt5867_fcie_reset(void)
{
    uint16_t v;
    uint32_t t;

    fcie_w16(MT5867_FCIE_BOOT_CFG_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_BOOT_CFG_OFF) & 0xFFFBU));
    fcie_w16(MT5867_FCIE_SDIO_CTL_OFF, 0x0003U);
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_SD_CTL_OFF) & ~FCIE_SD_CTL_JOB_START));

    fcie_w16(MT5867_FCIE_RST_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_RST_OFF) & 0xFFFEU));
    for (t = 0U; t < 1000U; ++t) {
        if ((fcie_r16(MT5867_FCIE_RST_OFF) & 0x000EU) == 0x000EU) {
            break;
        }
        mt5867_udelay(1U);
    }
    fcie_w16(MT5867_FCIE_RST_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_RST_OFF) | 0x0001U));
    for (t = 0U; t < 1000U; ++t) {
        if ((fcie_r16(MT5867_FCIE_RST_OFF) & 0x000EU) == 0x0000U) {
            break;
        }
        mt5867_udelay(1U);
    }

    fcie_w16(MT5867_FCIE_INT_EN_OFF, 0x0000U);
    fcie_w16(MT5867_FCIE_FUNC_CTL_OFF, 0x0001U);

    v = (uint16_t)((fcie_r16(MT5867_FCIE_CMD_RSP_SZ_OFF) & 0xC0FFU) | 0x0500U);
    fcie_w16(MT5867_FCIE_CMD_RSP_SZ_OFF, v);
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, 0x0000U);
    fcie_w16(MT5867_FCIE_SD_MODE_OFF, 0x0001U);
    fcie_w16(MT5867_FCIE_BLK_SIZE_OFF, 512U);
    fcie_w16(MT5867_FCIE_RSP_SHIFT_OFF, 0x0000U);
    fcie_w16(MT5867_FCIE_RX_SHIFT_OFF, 0x0000U);
    fcie_w16(MT5867_FCIE_WR_SBIT_OFF, 0x0000U);
    fcie_w16(MT5867_FCIE_RD_SBIT_OFF, 0x0000U);
    mt5867_fcie_clear_events();
    return 0;
}

int mt5867_fcie_cifd_read(uint8_t *buf, uint32_t bytes)
{
    uint32_t i, words = bytes >> 1;

    if (!buf || bytes > 512U || (bytes & 1U) != 0U) {
        return -1;
    }
    for (i = 0U; i < words; ++i) {
        uint16_t w = mmio_read16(MT5867_FCIE_CIFD_BASE + (i << 2));
        buf[i * 2U] = (uint8_t)(w & 0xFFU);
        buf[i * 2U + 1U] = (uint8_t)(w >> 8);
    }
    fcie_w16(MT5867_FCIE_CIFD_EVT_OFF, 0x0001U);
    fcie_w16(MT5867_FCIE_CIFD_EVT_OFF, 0x0002U);
    return 0;
}

int mt5867_fcie_cifd_write(const uint8_t *buf, uint32_t bytes)
{
    uint32_t i, words = bytes >> 1;

    if (!buf || bytes > 512U || (bytes & 1U) != 0U) {
        return -1;
    }
    for (i = 0U; i < words; ++i) {
        uint16_t w = (uint16_t)buf[i * 2U] | ((uint16_t)buf[i * 2U + 1U] << 8);
        mmio_write16(MT5867_FCIE_CIFD_BASE + (i << 2), w);
    }
    fcie_w16(MT5867_FCIE_CIFD_EVT_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_CIFD_EVT_OFF) | 0x0004U));
    return 0;
}

int mt5867_fcie_send_cmd(uint16_t sd_mode, uint16_t sd_ctrl, uint32_t arg,
                         uint8_t cmd_idx, uint8_t rsp_bytes, uint8_t *rsp_buf)
{
    uint16_t w0, w1, w2, sz, ctl;
    uint32_t i, tries;
    int rc;

    sz = (uint16_t)((fcie_r16(MT5867_FCIE_CMD_RSP_SZ_OFF) & 0xFFC0U) | (rsp_bytes & 0x3FU));
    fcie_w16(MT5867_FCIE_CMD_RSP_SZ_OFF, sz);
    fcie_w16(MT5867_FCIE_SD_MODE_OFF, sd_mode);

    w0 = (uint16_t)((cmd_idx | 0x40U) | ((arg >> 24) << 8));
    w1 = (uint16_t)(((arg >> 16) & 0xFFU) | (arg & 0xFF00U));
    w2 = (uint16_t)(arg & 0xFFU);

    ctl = (uint16_t)(fcie_r16(MT5867_FCIE_SD_CTL_OFF) & ~FCIE_SD_CTL_JOB_START);
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, (uint16_t)(ctl | FCIE_SD_CTL_CIFC_EN));
    for (tries = 0U; tries < 16U; ++tries) {
        fcie_w16(MT5867_FCIE_CIFC_OFF + 0x00U, w0);
        fcie_w16(MT5867_FCIE_CIFC_OFF + 0x04U, w1);
        fcie_w16(MT5867_FCIE_CIFC_OFF + 0x08U, w2);
        if (fcie_r16(MT5867_FCIE_CIFC_OFF + 0x00U) == w0 &&
            fcie_r16(MT5867_FCIE_CIFC_OFF + 0x04U) == w1 &&
            (fcie_r16(MT5867_FCIE_CIFC_OFF + 0x08U) & 0xFFU) == w2) {
            break;
        }
    }
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, (uint16_t)(ctl & ~FCIE_SD_CTL_CIFC_EN));

    if (cmd_idx != 12U) {
        rc = fcie_wait_d0_high(10000U);
        if (rc != 0) {
            return rc;
        }
    }

    fcie_w16(MT5867_FCIE_SD_CTL_OFF, sd_ctrl);
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, (uint16_t)(sd_ctrl | FCIE_SD_CTL_JOB_START));

    rc = fcie_wait_event(FCIE_EVT_CMD_END);
    if (rc != 0) {
        return rc;
    }

    if (rsp_bytes > 0U) {
        /* CMD1 returns R3 (OCR) whose CRC7 bits are 0x7F; check timeout only */
        uint16_t err_mask = (cmd_idx == 1U) ? FCIE_SD_STS_RSP_TO_BIT : FCIE_SD_STS_CMD_ERR_MASK;
        if ((fcie_r16(MT5867_FCIE_SD_STS_OFF) & err_mask) != 0U) {
            return -3;
        }
    }

    if (rsp_buf && rsp_bytes > 0U) {
        uint32_t words = (uint32_t)(rsp_bytes + 1U) >> 1;
        for (i = 0U; i < words; ++i) {
            uint16_t rw = fcie_r16(MT5867_FCIE_CIFC_OFF + (i << 2));
            rsp_buf[i * 2U] = (uint8_t)(rw & 0xFFU);
            if (i * 2U + 1U < rsp_bytes) {
                rsp_buf[i * 2U + 1U] = (uint8_t)(rw >> 8);
            }
        }
    }
    return 0;
}

static uint32_t rsp_be32(const uint8_t *b)
{
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
           ((uint32_t)b[2] << 8)  | (uint32_t)b[3];
}

int mt5867_fcie_read_ext_csd(uint8_t out_ext_csd[512])
{
    uint32_t cpu_addr = (uint32_t)(uintptr_t)out_ext_csd;
    uint32_t dma_addr;
    uint8_t rsp[8];
    int rc;

    if (!out_ext_csd) {
        return -1;
    }
    mt5867_dma_sync_from_dev(cpu_addr, 512U);
    mt5867_fcie_clear_events();
    mt5867_fcie_mask_ctrl_bits();
    dma_addr = mt5867_pa_to_miu_bus(cpu_addr);

    fcie_w16(MT5867_FCIE_JOB_BL_CNT_OFF, 1U);
    fcie_w16(MT5867_FCIE_BLK_SIZE_OFF, 512U);
    fcie_w16(MT5867_FCIE_DMA_ADDR_LO_OFF, (uint16_t)(dma_addr & 0xFFFFU));
    fcie_w16(MT5867_FCIE_DMA_ADDR_HI_OFF, (uint16_t)(dma_addr >> 16));
    fcie_w16(MT5867_FCIE_DMA_LEN_LO_OFF, 512U);
    fcie_w16(MT5867_FCIE_DMA_LEN_HI_OFF, 0U);

    rc = mt5867_fcie_send_cmd(g_card.sd_mode ? g_card.sd_mode : 0x0001U,
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN | FCIE_SD_CTL_DTRX_EN,
                              0U, 8U, 5U, rsp);
    if (rc != 0) {
        return rc;
    }
    rc = fcie_wait_event(FCIE_EVT_DMA_END);
    if (rc != 0) {
        return rc;
    }
    mt5867_dma_sync_from_dev(cpu_addr, 512U);
    return 0;
}

int mt5867_fcie_switch(uint8_t index, uint8_t value)
{
    uint32_t arg = (3U << 24) | ((uint32_t)index << 16) | ((uint32_t)value << 8) | 1U;
    uint8_t rsp[8];
    int rc;

    if (!g_card.ready) {
        return -1;
    }
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(g_card.sd_mode ? g_card.sd_mode : 0x0001U,
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                              arg, 6U, 5U, rsp);
    if (rc == 0) {
        (void)fcie_wait_d0_high(10000U);
        if (index == 183U) {
            g_card.bus_width = value;
            if ((value & 0x0FU) == 2U) {
                g_card.sd_mode = 0x0005U;
            } else if ((value & 0x0FU) == 1U) {
                g_card.sd_mode = 0x0003U;
            } else {
                g_card.sd_mode = 0x0001U;
            }
        }
        if (index == 179U) g_card.part_config = value;
    }
    return rc;
}

int mt5867_fcie_card_init(uint32_t *out_blocks)
{
    uint8_t rsp[18];
    uint32_t tries;
    int rc;

    memset(&g_card, 0, sizeof(g_card));
    g_card.sd_mode = 0x0001U;
    mt5867_fcie_platform_init();
    mt5867_fcie_reset();

    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN, 0U, 0U, 0U, NULL);
    if (rc != 0) return rc;

    for (tries = 0U; tries < 64U; ++tries) {
        mt5867_fcie_clear_events();
        rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                                  0x40FF8080U, 1U, 5U, rsp);
        if (rc != 0) return rc;
        g_card.ocr = rsp_be32(&rsp[1]);
        if (g_card.ocr & 0x80000000U) {
            g_card.high_cap = (g_card.ocr & 0x40000000U) ? 1 : 0;
            break;
        }
        mt5867_udelay(100U);
    }
    if ((g_card.ocr & 0x80000000U) == 0U) return -4;

    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U,
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN | FCIE_SD_CTL_RSPR2_EN,
                              0U, 2U, 16U, rsp);
    if (rc != 0) return rc;
    g_card.cid[0] = rsp_be32(&rsp[1]);
    g_card.cid[1] = rsp_be32(&rsp[5]);
    g_card.cid[2] = rsp_be32(&rsp[9]);
    g_card.cid[3] = rsp_be32(&rsp[13]);

    g_card.rca = 1U;
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                              g_card.rca << 16, 3U, 5U, rsp);
    if (rc != 0) return rc;

    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U,
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN | FCIE_SD_CTL_RSPR2_EN,
                              g_card.rca << 16, 9U, 16U, rsp);
    if (rc != 0) return rc;
    g_card.csd[0] = rsp_be32(&rsp[1]);
    g_card.csd[1] = rsp_be32(&rsp[5]);
    g_card.csd[2] = rsp_be32(&rsp[9]);
    g_card.csd[3] = rsp_be32(&rsp[13]);

    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                              g_card.rca << 16, 7U, 5U, rsp);
    if (rc != 0) return rc;

    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                              512U, 16U, 5U, rsp);
    if (rc != 0) return rc;

    mt5867_fcie_clock_setting(0x01U); /* 20 MHz SDR transfer clock */

    g_card.ready = 1;
    if (mt5867_fcie_read_ext_csd(g_card.ext_csd) == 0) {
        uint32_t sec_cnt = (uint32_t)g_card.ext_csd[212] |
                           ((uint32_t)g_card.ext_csd[213] << 8) |
                           ((uint32_t)g_card.ext_csd[214] << 16) |
                           ((uint32_t)g_card.ext_csd[215] << 24);
        g_card.ext_csd_valid = 1;
        g_card.part_config = g_card.ext_csd[179];
        g_card.bus_width = g_card.ext_csd[183];
        if (sec_cnt > 0U) {
            g_card.total_blocks = sec_cnt;
        }
    }
    if (g_card.total_blocks == 0U) {
        g_card.total_blocks = g_card.high_cap ? 0x00E90000U : 0x00100000U;
    }
    if (out_blocks) {
        *out_blocks = g_card.total_blocks;
    }
    return 0;
}

static int fcie_read_burst(uint32_t lba, uint32_t count, void *buf)
{
    uint32_t cpu_addr = (uint32_t)(uintptr_t)buf;
    uint32_t dma_addr;
    uint32_t byte_len = count * 512U;
    uint32_t arg = g_card.high_cap ? lba : (lba << 9);
    uint8_t cmd = (count > 1U) ? 18U : 17U;
    uint8_t rsp[8];
    int rc;

    mt5867_dma_sync_from_dev(cpu_addr, byte_len);
    mt5867_fcie_clear_events();
    mt5867_fcie_mask_ctrl_bits();
    dma_addr = mt5867_pa_to_miu_bus(cpu_addr);

    fcie_w16(MT5867_FCIE_JOB_BL_CNT_OFF, (uint16_t)count);
    fcie_w16(MT5867_FCIE_BLK_SIZE_OFF, 512U);
    fcie_w16(MT5867_FCIE_DMA_ADDR_LO_OFF, (uint16_t)(dma_addr & 0xFFFFU));
    fcie_w16(MT5867_FCIE_DMA_ADDR_HI_OFF, (uint16_t)(dma_addr >> 16));
    fcie_w16(MT5867_FCIE_DMA_LEN_LO_OFF, (uint16_t)(byte_len & 0xFFFFU));
    fcie_w16(MT5867_FCIE_DMA_LEN_HI_OFF, (uint16_t)(byte_len >> 16));

    rc = mt5867_fcie_send_cmd((uint16_t)(g_card.sd_mode | FCIE_SD_MODE_DATA_SYNC),
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN | FCIE_SD_CTL_DTRX_EN,
                              arg, cmd, 5U, rsp);
    if (rc != 0) return rc;

    rc = fcie_wait_event(FCIE_EVT_DMA_END);
    if (rc != 0) return rc;
    if ((fcie_r16(MT5867_FCIE_SD_STS_OFF) & FCIE_SD_STS_DAT_ERR_MASK) != 0U) {
        return -5;
    }
    mt5867_dma_sync_from_dev(cpu_addr, byte_len);

    if (count > 1U) {
        mt5867_fcie_clear_events();
        (void)mt5867_fcie_send_cmd(g_card.sd_mode, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                                   0U, 12U, 5U, rsp);
    }
    return 0;
}

int mt5867_fcie_read_blocks(uint32_t lba, uint32_t count, void *buf)
{
    uint8_t *p = (uint8_t *)buf;
    uint32_t done = 0U;

    if (!g_card.ready || count == 0U || !buf) {
        return -1;
    }

    while (done < count) {
        uint32_t burst = count - done;
        uint32_t tries;
        int rc = -1;

        if (burst > FCIE_MAX_BURST_BLKS) {
            burst = FCIE_MAX_BURST_BLKS;
        }
        for (tries = 0U; tries < 3U; ++tries) {
            rc = fcie_read_burst(lba + done, burst, p + done * 512U);
            if (rc == 0) {
                break;
            }
            (void)mt5867_fcie_reset();
        }
        if (rc != 0) {
            return rc;
        }
        done += burst;
    }
    return 0;
}

int mt5867_fcie_write_blocks(uint32_t lba, uint32_t count, const void *buf)
{
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t i;

    if (!g_card.ready || count == 0U || !buf) {
        return -1;
    }

    mt5867_dma_sync_to_dev((uint32_t)(uintptr_t)buf, count * 512U);
    for (i = 0U; i < count; ++i) {
        uint32_t cpu_addr = (uint32_t)(uintptr_t)(p + i * 512U);
        uint32_t dma_addr = mt5867_pa_to_miu_bus(cpu_addr);
        uint32_t arg = g_card.high_cap ? (lba + i) : ((lba + i) << 9);
        uint8_t rsp[8];
        int rc;

        mt5867_fcie_clear_events();
        mt5867_fcie_mask_ctrl_bits();
        fcie_w16(MT5867_FCIE_JOB_BL_CNT_OFF, 1U);
        fcie_w16(MT5867_FCIE_BLK_SIZE_OFF, 512U);
        fcie_w16(MT5867_FCIE_DMA_ADDR_LO_OFF, (uint16_t)(dma_addr & 0xFFFFU));
        fcie_w16(MT5867_FCIE_DMA_ADDR_HI_OFF, (uint16_t)(dma_addr >> 16));
        fcie_w16(MT5867_FCIE_DMA_LEN_LO_OFF, 512U);
        fcie_w16(MT5867_FCIE_DMA_LEN_HI_OFF, 0U);

        rc = mt5867_fcie_send_cmd((uint16_t)(g_card.sd_mode | FCIE_SD_MODE_DATA_SYNC),
                                  FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                                  arg, 24U, 5U, rsp);
        if (rc != 0) return rc;

        rc = fcie_wait_d0_high(10000U);
        if (rc != 0) return rc;

        fcie_w16(MT5867_FCIE_SD_CTL_OFF, FCIE_SD_CTL_DTRX_EN | FCIE_SD_CTL_DAT_DIR_W);
        fcie_w16(MT5867_FCIE_SD_CTL_OFF,
                 FCIE_SD_CTL_DTRX_EN | FCIE_SD_CTL_DAT_DIR_W | FCIE_SD_CTL_JOB_START);

        rc = fcie_wait_event(FCIE_EVT_DMA_END);
        if (rc != 0) return rc;
        if ((fcie_r16(MT5867_FCIE_SD_STS_OFF) & FCIE_SD_STS_DAT_ERR_MASK) != 0U) {
            return -5;
        }
    }
    return 0;
}

void mt5867_fcie_print_card_info(void)
{
    if (!g_card.ready) {
        kprintf("FCIE: card not initialized\n");
        return;
    }
    kprintf("FCIE eMMC: RCA=%u OCR=0x%08x %s clk=0x%02x blocks=%u (%u MiB)\n",
            g_card.rca, g_card.ocr, g_card.high_cap ? "HC" : "SC",
            (uint32_t)g_card.clk_param, g_card.total_blocks, g_card.total_blocks >> 11);
    kprintf("  CID: %08x %08x %08x %08x\n",
            g_card.cid[0], g_card.cid[1], g_card.cid[2], g_card.cid[3]);
    if (g_card.ext_csd_valid) {
        kprintf("  EXT_CSD rev=%u part_cfg=0x%02x bus_w=%u hs=%u boot_kb=%u\n",
                (uint32_t)g_card.ext_csd[192], (uint32_t)g_card.part_config,
                (uint32_t)g_card.bus_width, (uint32_t)g_card.ext_csd[185],
                (uint32_t)g_card.ext_csd[226] * 128U);
    }
}
