#ifndef MT5867_MMAP_TABLE_H
#define MT5867_MMAP_TABLE_H

#include <stdint.h>

typedef struct {
    const char *name;
    uint32_t    miu_off;
    uint32_t    size;
} mt5867_mmap_entry_t;

const mt5867_mmap_entry_t *mt5867_mmap_find(const char *name);
void                       mt5867_mmap_dump(void);
int                        mt5867_mmap_export_env(const char *name);
void                       mt5867_miu_dump(void);

#endif /* MT5867_MMAP_TABLE_H */
