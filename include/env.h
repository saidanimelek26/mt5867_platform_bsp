#ifndef MT5867_ENV_H
#define MT5867_ENV_H

#include <stdint.h>
#include <stddef.h>

void        env_init_defaults(void);
const char *env_get(const char *name);
int         env_set(const char *name, const char *val);
int         env_del(const char *name);
int         env_bootargs_add(const char *key, const char *val);
int         env_bootargs_del(const char *key);
void        env_print_all(void);
int         env_save(uint32_t dst_addr);
int         env_load(uint32_t src_addr);
int         env_save_emmc(void);
int         env_load_emmc(void);
uint32_t    env_crc32(void);
uint32_t    env_storage_addr(void);
size_t      env_used_bytes(void);

#endif /* MT5867_ENV_H */
