#include "xmodem.h"
#include "mt5867_drivers.h"
#include "libc.h"

#define XM_SOH  0x01
#define XM_STX  0x02
#define XM_EOT  0x04
#define XM_ACK  0x06
#define XM_NAK  0x15
#define XM_CAN  0x18
#define XM_CRC  'C'

static uint16_t crc16_ccitt(const uint8_t *data, uint32_t len)
{
    uint16_t crc = 0U;
    uint32_t i;
    int b;

    for (i = 0U; i < len; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (b = 0; b < 8; ++b) {
            if (crc & 0x8000U) {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

static int getc_timeout(uint32_t polls)
{
    while (polls-- > 0U) {
        if (mt5867_serial_tstc()) {
            return mt5867_serial_getc();
        }
        mt5867_udelay(10U);
    }
    return -1;
}

int xmodem_recv(uint32_t dst_addr, uint32_t max_bytes, uint32_t *out_bytes)
{
    uint8_t pkt[1024];
    uint8_t expect_seq = 1U;
    uint32_t total = 0U;
    uint32_t retries = 0U;
    int started = 0;

    while (retries < 16U) {
        int hdr;
        uint32_t plen, i;
        int s1, s2, c_hi, c_lo;
        uint16_t rx_crc, calc_crc;

        if (!started) {
            mt5867_serial_putc_raw(XM_CRC);
        }

        hdr = getc_timeout(5000U);
        if (hdr < 0) {
            retries++;
            continue;
        }

        if (hdr == XM_EOT) {
            mt5867_serial_putc_raw(XM_ACK);
            if (out_bytes) *out_bytes = total;
            return 0;
        }
        if (hdr == XM_CAN) {
            return -1;
        }
        if (hdr == XM_SOH) {
            plen = 128U;
        } else if (hdr == XM_STX) {
            plen = 1024U;
        } else {
            mt5867_serial_putc_raw(XM_NAK);
            retries++;
            continue;
        }

        started = 1;
        s1 = getc_timeout(2000U);
        s2 = getc_timeout(2000U);
        if (s1 < 0 || s2 < 0) {
            mt5867_serial_putc_raw(XM_NAK);
            retries++;
            continue;
        }
        for (i = 0U; i < plen; ++i) {
            int b = getc_timeout(2000U);
            if (b < 0) {
                mt5867_serial_putc_raw(XM_NAK);
                retries++;
                goto next_pkt;
            }
            pkt[i] = (uint8_t)b;
        }
        c_hi = getc_timeout(2000U);
        c_lo = getc_timeout(2000U);
        if (c_hi < 0 || c_lo < 0) {
            mt5867_serial_putc_raw(XM_NAK);
            retries++;
            continue;
        }

        rx_crc = (uint16_t)(((uint16_t)c_hi << 8) | (uint16_t)c_lo);
        calc_crc = crc16_ccitt(pkt, plen);
        if (((s1 + s2) & 0xFF) != 0xFF || rx_crc != calc_crc) {
            mt5867_serial_putc_raw(XM_NAK);
            retries++;
            continue;
        }

        if ((uint8_t)s1 == expect_seq) {
            if (total + plen > max_bytes) {
                mt5867_serial_putc_raw(XM_CAN);
                return -2;
            }
            memcpy((void *)(uintptr_t)(dst_addr + total), pkt, plen);
            total += plen;
            expect_seq++;
            retries = 0U;
            mt5867_serial_putc_raw(XM_ACK);
        } else if ((uint8_t)s1 == (uint8_t)(expect_seq - 1U)) {
            mt5867_serial_putc_raw(XM_ACK);
        } else {
            mt5867_serial_putc_raw(XM_CAN);
            return -3;
        }
next_pkt:
        ;
    }
    return -1;
}
