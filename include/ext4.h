#ifndef MT5867_EXT4_H
#define MT5867_EXT4_H

#include <stdint.h>

int ext4_mount(uint32_t part_start_lba);
int ext4_ls(const char *path);
int ext4_filesize(const char *path, uint32_t *out_size);
int ext4_load(const char *path, uint32_t dst_addr, uint32_t max_bytes, uint32_t *out_bytes);

#endif /* MT5867_EXT4_H */
