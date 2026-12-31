#include "libc.h"

void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    if ((((uintptr_t)d | (uintptr_t)s) & 3U) == 0U) {
        uint32_t *dw = (uint32_t *)d;
        const uint32_t *sw = (const uint32_t *)s;
        while (n >= 4U) {
            *dw++ = *sw++;
            n -= 4U;
        }
        d = (uint8_t *)dw;
        s = (const uint8_t *)sw;
    }
    while (n-- > 0U) {
        *d++ = *s++;
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s || d >= s + n) {
        return memcpy(dst, src, n);
    }
    while (n-- > 0U) {
        d[n] = s[n];
    }
    return dst;
}

void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    uint8_t b = (uint8_t)c;

    if (((uintptr_t)d & 3U) == 0U && n >= 4U) {
        uint32_t w = (uint32_t)b | ((uint32_t)b << 8) | ((uint32_t)b << 16) | ((uint32_t)b << 24);
        uint32_t *dw = (uint32_t *)d;
        while (n >= 4U) {
            *dw++ = w;
            n -= 4U;
        }
        d = (uint8_t *)dw;
    }
    while (n-- > 0U) {
        *d++ = b;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    while (n-- > 0U) {
        if (*pa != *pb) {
            return (int)*pa - (int)*pb;
        }
        pa++;
        pb++;
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0U;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    while (n > 0U && *a && *a == *b) {
        a++;
        b++;
        n--;
    }
    if (n == 0U) {
        return 0;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i;
    for (i = 0U; i < n && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    for (; i < n; ++i) {
        dst[i] = '\0';
    }
    return dst;
}

char *strchr(const char *s, int c)
{
    while (*s != '\0') {
        if (*s == (char)c) {
            return (char *)s;
        }
        s++;
    }
    return (c == 0) ? (char *)s : NULL;
}

uint32_t udivmod32(uint32_t n, uint32_t d, uint32_t *rem_out)
{
    uint32_t q = 0U;
    uint32_t r = 0U;
    int i;

    if (d == 0U) {
        if (rem_out) {
            *rem_out = 0U;
        }
        return 0U;
    }
    for (i = 31; i >= 0; --i) {
        r = (r << 1) | ((n >> i) & 1U);
        if (r >= d) {
            r -= d;
            q |= (1U << i);
        }
    }
    if (rem_out) {
        *rem_out = r;
    }
    return q;
}

static int digit_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

uint32_t strtoul(const char *s, const char **endp, int base)
{
    uint32_t val = 0U;
    int d;

    while (*s == ' ' || *s == '\t') {
        s++;
    }
    if (base == 0) {
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            base = 16;
            s += 2;
        } else if (s[0] == '0') {
            base = 8;
            s++;
        } else {
            base = 10;
        }
    } else if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    while ((d = digit_val(*s)) >= 0 && d < base) {
        val = val * (uint32_t)base + (uint32_t)d;
        s++;
    }
    if (endp) {
        *endp = s;
    }
    return val;
}

static void emit_ch(char *buf, size_t size, size_t *pos, char c)
{
    if (*pos + 1U < size) {
        buf[*pos] = c;
    }
    (*pos)++;
}

static void emit_num(char *buf, size_t size, size_t *pos, uint32_t val,
                     uint32_t base, int upper, int width, char pad)
{
    static const char lo[] = "0123456789abcdef";
    static const char hi[] = "0123456789ABCDEF";
    const char *digits = upper ? hi : lo;
    char tmp[16];
    int n = 0;

    if (val == 0U) {
        tmp[n++] = '0';
    } else {
        while (val > 0U && n < (int)sizeof(tmp)) {
            uint32_t rem = 0U;
            val = udivmod32(val, base, &rem);
            tmp[n++] = digits[rem];
        }
    }
    while (n < width) {
        emit_ch(buf, size, pos, pad);
        width--;
    }
    while (n > 0) {
        emit_ch(buf, size, pos, tmp[--n]);
    }
}

int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    size_t pos = 0U;

    while (*fmt != '\0') {
        char pad = ' ';
        int left = 0;
        int width = 0;
        if (*fmt != '%') {
            emit_ch(buf, size, &pos, *fmt++);
            continue;
        }
        fmt++;
        if (*fmt == '-') {
            left = 1;
            fmt++;
        }
        if (*fmt == '0' && !left) {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        if (*fmt == 'l') {
            fmt++;
            if (*fmt == 'l') fmt++;
        }
        switch (*fmt) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            size_t len;
            int pad_cnt;
            if (!s) s = "(null)";
            len = strlen(s);
            pad_cnt = (width > (int)len) ? (width - (int)len) : 0;
            if (!left) {
                while (pad_cnt-- > 0) emit_ch(buf, size, &pos, ' ');
            }
            while (*s) {
                emit_ch(buf, size, &pos, *s++);
            }
            if (left) {
                while (pad_cnt-- > 0) emit_ch(buf, size, &pos, ' ');
            }
            break;
        }
        case 'c':
            emit_ch(buf, size, &pos, (char)va_arg(ap, int));
            break;
        case 'd':
        case 'i': {
            int32_t v = va_arg(ap, int32_t);
            if (v < 0) {
                emit_ch(buf, size, &pos, '-');
                if (width > 0) width--;
                emit_num(buf, size, &pos, (uint32_t)(-(v + 1)) + 1U, 10U, 0, width, pad);
            } else {
                emit_num(buf, size, &pos, (uint32_t)v, 10U, 0, width, pad);
            }
            break;
        }
        case 'u':
            emit_num(buf, size, &pos, va_arg(ap, uint32_t), 10U, 0, width, pad);
            break;
        case 'x':
            emit_num(buf, size, &pos, va_arg(ap, uint32_t), 16U, 0, width, pad);
            break;
        case 'X':
            emit_num(buf, size, &pos, va_arg(ap, uint32_t), 16U, 1, width, pad);
            break;
        case 'p':
            emit_ch(buf, size, &pos, '0');
            emit_ch(buf, size, &pos, 'x');
            emit_num(buf, size, &pos, (uint32_t)(uintptr_t)va_arg(ap, void *), 16U, 0, 8, '0');
            break;
        case '%':
            emit_ch(buf, size, &pos, '%');
            break;
        case '\0':
            goto done;
        default:
            emit_ch(buf, size, &pos, '%');
            emit_ch(buf, size, &pos, *fmt);
            break;
        }
        fmt++;
    }
done:
    if (size > 0U) {
        buf[(pos < size) ? pos : (size - 1U)] = '\0';
    }
    return (int)pos;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kvsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
