#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include "mt5867_mmap.h"
#include "mt5867_config.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "libc.h"

int mt5867_serial_init(void)
{
    return 0; /* pinmux and baud divisor configured by boot1 */
}

void mt5867_serial_putc_raw(char c)
{
    while ((mmio_read32(MT5867_UART0_BASE + MT5867_UART_LSR_OFF) &
            (MT5867_UART_LSR_THRE | MT5867_UART_LSR_TEMT)) !=
           (MT5867_UART_LSR_THRE | MT5867_UART_LSR_TEMT)) {
    }
    mmio_write32(MT5867_UART0_BASE + MT5867_UART_RBR_THR_OFF, (uint32_t)(uint8_t)c);
}

void mt5867_serial_putc(char c)
{
    if (c == '\n') {
        mt5867_serial_putc_raw('\r');
    }
    mt5867_serial_putc_raw(c);
}

void mt5867_serial_puts(const char *s)
{
    while (*s != '\0') {
        mt5867_serial_putc(*s++);
    }
}

int mt5867_serial_tstc(void)
{
    return (int)(mmio_read32(MT5867_UART0_BASE + MT5867_UART_LSR_OFF) & MT5867_UART_LSR_DR);
}

int mt5867_serial_getc(void)
{
    while (!mt5867_serial_tstc()) {
    }
    return (int)(mmio_read32(MT5867_UART0_BASE + MT5867_UART_RBR_THR_OFF) & 0xFFU);
}

void mt5867_serial_flush(void)
{
    uint32_t limit = 100000U;
    while ((mmio_read32(MT5867_UART0_BASE + MT5867_UART_LSR_OFF) &
            (MT5867_UART_LSR_THRE | MT5867_UART_LSR_TEMT)) !=
           (MT5867_UART_LSR_THRE | MT5867_UART_LSR_TEMT)) {
        if (--limit == 0U) {
            break;
        }
    }
}

void mt5867_serial_disable_pad(void)
{
    uint32_t v = mmio_read32(MT5867_RIU_BASE + MT5867_RIU_UART_PAD_OFF);
    mmio_write32(MT5867_RIU_BASE + MT5867_RIU_UART_PAD_OFF, v & ~MT5867_RIU_UART_PAD_MASK);
}

int kprintf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kvsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    mt5867_serial_puts(buf);
    return n;
}

size_t mt5867_serial_readline(char *buf, size_t max_len)
{
    size_t len = 0U;

    if (max_len < 2U) {
        return 0U;
    }

    for (;;) {
        int c = mt5867_serial_getc();
        if (c == '\r' || c == '\n') {
            mt5867_serial_puts("\n");
            buf[len] = '\0';
            return len;
        }
        if ((c == '\b' || c == 0x7f) && len > 0U) {
            len--;
            mt5867_serial_puts("\b \b");
            continue;
        }
        if (c == 0x03) { /* Ctrl-C */
            mt5867_serial_puts("^C\n");
            buf[0] = '\0';
            return 0U;
        }
        if (c >= 0x20 && c <= 0x7e && len + 1U < max_len) {
            buf[len++] = (char)c;
            mt5867_serial_putc((char)c);
        }
    }
}
