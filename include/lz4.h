#ifndef MT5867_LZ4_H
#define MT5867_LZ4_H

#include <stdint.h>
#include <stddef.h>

int lz4_decompress_block(const uint8_t *src, size_t src_len,
                         uint8_t *dst, size_t dst_cap);
int lz4_decompress_auto(const uint8_t *src, size_t src_len,
                        uint8_t *dst, size_t dst_cap);

#endif /* MT5867_LZ4_H */
