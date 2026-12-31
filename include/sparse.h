#ifndef MT5867_SPARSE_H
#define MT5867_SPARSE_H

#include <stdint.h>

#define SPARSE_HEADER_MAGIC 0xED26FF3AUL

int sparse_inspect(uint32_t src_addr);
int sparse_unpack_ram(uint32_t src_addr, uint32_t dst_addr, uint32_t dst_max, uint32_t *out_bytes);
int sparse_write_mmc(uint32_t src_addr, uint32_t start_lba, uint32_t max_lbas, uint32_t *out_bytes);

#endif /* MT5867_SPARSE_H */
