#include <stdint.h>
#include "mt5867_mmap.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "libc.h"

#define FCIE_POLL_LIMIT 200000U

typedef struct {
    uint32_t ocr;
    uint32_t rca;
    uint32_t cid[4];
    uint32_t csd[4];
    uint32_t total_blocks;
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

static int fcie_wait_event(uint16_t mask)
{
    uint32_t t = FCIE_POLL_LIMIT;
    while (t-- > 0U) {
        uint16_t ev = fcie_r16(MT5867_FCIE_EVENT_OFF);
        if ((ev & mask) == mask) {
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

    fcie_w16(MT5867_FCIE_BOOT_CFG_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_BOOT_CFG_OFF) & 0xFFFBU));
    fcie_w16(MT5867_FCIE_RST_OFF, 0x0000U);
    mt5867_udelay(10U);
    fcie_w16(MT5867_FCIE_RST_OFF, 0x0001U);

    fcie_w16(MT5867_FCIE_INT_EN_OFF, 0x0000U);
    fcie_w16(MT5867_FCIE_FUNC_CTL_OFF, 0x0001U);

    v = (uint16_t)((fcie_r16(MT5867_FCIE_CMD_RSP_SZ_OFF) & 0xC0FFU) | 0x0500U);
    fcie_w16(MT5867_FCIE_CMD_RSP_SZ_OFF, v);
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, 0x0000U);
    fcie_w16(MT5867_FCIE_SD_MODE_OFF, 0x0001U);
    fcie_w16(MT5867_FCIE_BLK_SIZE_OFF, 512U);
    mt5867_fcie_clear_events();
    return 0;
}

int mt5867_fcie_send_cmd(uint16_t sd_mode, uint16_t sd_ctrl, uint32_t arg,
                         uint8_t cmd_idx, uint8_t rsp_bytes, uint8_t *rsp_buf)
{
    uint16_t w0, w1, w2, sz;
    uint32_t i;
    int rc;

    sz = (uint16_t)((fcie_r16(MT5867_FCIE_CMD_RSP_SZ_OFF) & 0xFFC0U) | (rsp_bytes & 0x3FU));
    fcie_w16(MT5867_FCIE_CMD_RSP_SZ_OFF, sz);
    fcie_w16(MT5867_FCIE_SD_MODE_OFF, sd_mode);

    w0 = (uint16_t)((cmd_idx | 0x40U) | ((arg >> 24) << 8));
    w1 = (uint16_t)(((arg >> 16) & 0xFFU) | (arg & 0xFF00U));
    w2 = (uint16_t)(arg & 0xFFU);

    fcie_w16(MT5867_FCIE_SD_CTL_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_SD_CTL_OFF) | FCIE_SD_CTL_CIFC_EN));
    fcie_w16(MT5867_FCIE_CIFC_OFF + 0x00U, w0);
    fcie_w16(MT5867_FCIE_CIFC_OFF + 0x04U, w1);
    fcie_w16(MT5867_FCIE_CIFC_OFF + 0x08U, w2);
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, (uint16_t)(fcie_r16(MT5867_FCIE_SD_CTL_OFF) & ~FCIE_SD_CTL_CIFC_EN));

    fcie_w16(MT5867_FCIE_SD_CTL_OFF, sd_ctrl);
    fcie_w16(MT5867_FCIE_SD_CTL_OFF, (uint16_t)(sd_ctrl | FCIE_SD_CTL_JOB_START));

    rc = fcie_wait_event(FCIE_EVT_CMD_END);
    if (rc != 0) {
        return rc;
    }

    if (rsp_bytes > 0U && (fcie_r16(MT5867_FCIE_SD_STS_OFF) & FCIE_SD_STS_CMD_ERR_MASK) != 0U) {
        return -3;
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

int mt5867_fcie_card_init(uint32_t *out_blocks)
{
    uint8_t rsp[18];
    uint32_t tries;
    int rc;

    memset(&g_card, 0, sizeof(g_card));
    mt5867_fcie_reset();

    /* CMD0: GO_IDLE_STATE */
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN, 0U, 0U, 0U, NULL);
    if (rc != 0) {
        return rc;
    }

    /* CMD1: SEND_OP_COND (sector mode) */
    for (tries = 0U; tries < 64U; ++tries) {
        mt5867_fcie_clear_events();
        rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                                  0x40FF8080U, 1U, 5U, rsp);
        if (rc != 0) {
            return rc;
        }
        g_card.ocr = rsp_be32(&rsp[1]);
        if (g_card.ocr & 0x80000000U) {
            g_card.high_cap = (g_card.ocr & 0x40000000U) ? 1 : 0;
            break;
        }
        mt5867_udelay(100U);
    }
    if ((g_card.ocr & 0x80000000U) == 0U) {
        return -4;
    }

    /* CMD2: ALL_SEND_CID */
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U,
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN | FCIE_SD_CTL_RSPR2_EN,
                              0U, 2U, 16U, rsp);
    if (rc != 0) {
        return rc;
    }
    g_card.cid[0] = rsp_be32(&rsp[1]);
    g_card.cid[1] = rsp_be32(&rsp[5]);
    g_card.cid[2] = rsp_be32(&rsp[9]);
    g_card.cid[3] = rsp_be32(&rsp[13]);

    /* CMD3: SET_RELATIVE_ADDR (RCA=1) */
    g_card.rca = 1U;
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                              g_card.rca << 16, 3U, 5U, rsp);
    if (rc != 0) {
        return rc;
    }

    /* CMD9: SEND_CSD */
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U,
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN | FCIE_SD_CTL_RSPR2_EN,
                              g_card.rca << 16, 9U, 16U, rsp);
    if (rc != 0) {
        return rc;
    }
    g_card.csd[0] = rsp_be32(&rsp[1]);
    g_card.csd[1] = rsp_be32(&rsp[5]);
    g_card.csd[2] = rsp_be32(&rsp[9]);
    g_card.csd[3] = rsp_be32(&rsp[13]);

    /* CMD7: SELECT_CARD */
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                              g_card.rca << 16, 7U, 5U, rsp);
    if (rc != 0) {
        return rc;
    }

    /* CMD16: SET_BLOCKLEN 512 */
    mt5867_fcie_clear_events();
    rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                              512U, 16U, 5U, rsp);
    if (rc != 0) {
        return rc;
    }

    /* Standard 8 GiB eMMC default if high-cap CSD uses EXT_CSD */
    if (g_card.high_cap) {
        g_card.total_blocks = 0x00E90000U;
    } else {
        uint32_t c_size = ((g_card.csd[1] & 0x3FFU) << 2) | (g_card.csd[2] >> 30);
        uint32_t mult = 1U << (((g_card.csd[2] >> 15) & 0x7U) + 2U);
        uint32_t blen = 1U << ((g_card.csd[1] >> 16) & 0xFU);
        g_card.total_blocks = ((c_size + 1U) * mult * blen) >> 9;
    }
    g_card.ready = 1;
    if (out_blocks) {
        *out_blocks = g_card.total_blocks;
    }
    return 0;
}

int mt5867_fcie_read_blocks(uint32_t lba, uint32_t count, void *buf)
{
    uint32_t dma_addr = (uint32_t)(uintptr_t)buf;
    uint32_t byte_len = count * 512U;
    uint32_t arg = g_card.high_cap ? lba : (lba << 9);
    uint8_t cmd = (count > 1U) ? 18U : 17U;
    uint8_t rsp[8];
    int rc;

    if (!g_card.ready || count == 0U || count > 0xFFFFU || !buf) {
        return -1;
    }

    mt5867_fcie_clear_events();
    mt5867_fcie_mask_ctrl_bits();
    fcie_w16(MT5867_FCIE_JOB_BL_CNT_OFF, (uint16_t)count);
    fcie_w16(MT5867_FCIE_BLK_SIZE_OFF, 512U);
    fcie_w16(MT5867_FCIE_DMA_ADDR_LO_OFF, (uint16_t)(dma_addr & 0xFFFFU));
    fcie_w16(MT5867_FCIE_DMA_ADDR_HI_OFF, (uint16_t)(dma_addr >> 16));
    fcie_w16(MT5867_FCIE_DMA_LEN_LO_OFF, (uint16_t)(byte_len & 0xFFFFU));
    fcie_w16(MT5867_FCIE_DMA_LEN_HI_OFF, (uint16_t)(byte_len >> 16));

    rc = mt5867_fcie_send_cmd(0x0001U,
                              FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN | FCIE_SD_CTL_DTRX_EN,
                              arg, cmd, 5U, rsp);
    if (rc != 0) {
        return rc;
    }

    rc = fcie_wait_event(FCIE_EVT_DMA_END);
    if (rc != 0) {
        return rc;
    }
    if ((fcie_r16(MT5867_FCIE_SD_STS_OFF) & FCIE_SD_STS_DAT_ERR_MASK) != 0U) {
        return -5;
    }

    if (count > 1U) {
        mt5867_fcie_clear_events();
        (void)mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                                   0U, 12U, 5U, rsp);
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

    for (i = 0U; i < count; ++i) {
        uint32_t dma_addr = (uint32_t)(uintptr_t)(p + i * 512U);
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

        rc = mt5867_fcie_send_cmd(0x0001U, FCIE_SD_CTL_CMD_EN | FCIE_SD_CTL_RSP_EN,
                                  arg, 24U, 5U, rsp);
        if (rc != 0) {
            return rc;
        }

        fcie_w16(MT5867_FCIE_SD_CTL_OFF, FCIE_SD_CTL_DTRX_EN | FCIE_SD_CTL_DAT_DIR_W);
        fcie_w16(MT5867_FCIE_SD_CTL_OFF,
                 FCIE_SD_CTL_DTRX_EN | FCIE_SD_CTL_DAT_DIR_W | FCIE_SD_CTL_JOB_START);

        rc = fcie_wait_event(FCIE_EVT_DMA_END);
        if (rc != 0) {
            return rc;
        }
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
    kprintf("FCIE eMMC: RCA=%u OCR=0x%08x %s blocks=%u (%u MiB)\n",
            g_card.rca, g_card.ocr, g_card.high_cap ? "HC" : "SC",
            g_card.total_blocks, g_card.total_blocks >> 11);
    kprintf("  CID: %08x %08x %08x %08x\n",
            g_card.cid[0], g_card.cid[1], g_card.cid[2], g_card.cid[3]);
}
