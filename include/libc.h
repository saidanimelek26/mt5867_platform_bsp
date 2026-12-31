#ifndef MT5867_LIBC_H
#define MT5867_LIBC_H

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

void    *memcpy(void *dst, const void *src, size_t n);
void    *memmove(void *dst, const void *src, size_t n);
void    *memset(void *dst, int c, size_t n);
int      memcmp(const void *a, const void *b, size_t n);
size_t   strlen(const char *s);
int      strcmp(const char *a, const char *b);
int      strncmp(const char *a, const char *b, size_t n);
char    *strncpy(char *dst, const char *src, size_t n);
char    *strchr(const char *s, int c);
uint32_t strtoul(const char *s, const char **endp, int base);
uint32_t udivmod32(uint32_t n, uint32_t d, uint32_t *rem_out);
int      kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int      ksnprintf(char *buf, size_t size, const char *fmt, ...);

uint32_t crc32_calc(uint32_t seed, const void *data, size_t len);

void     heap_init(uint32_t start, uint32_t size);
void    *kmalloc(size_t size);
void     kfree(void *ptr);
void     heap_stats(uint32_t *total, uint32_t *used, uint32_t *free_bytes, uint32_t *blocks);

#endif /* MT5867_LIBC_H */
