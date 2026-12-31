#include "env.h"
#include "mmc.h"
#include "libc.h"
#include "mt5867_config.h"
#include "mt5867_drivers.h"

#define ENV_DATA_SIZE (CONFIG_ENV_SIZE - 4U)

typedef struct {
    uint32_t crc;
    uint8_t  data[ENV_DATA_SIZE];
} env_image_t;

static env_image_t g_env;

static const char *const g_default_env[] = {
    "baudrate=115200",
    "bootdelay=0",
    "board_id=MT9221",
    "ethaddr=02:58:67:00:00:01",
    "ipaddr=192.168.1.50",
    "serverip=192.168.1.1",
    "android_product=C06",
    "android_manufacturer=TCL",
    "bootcmd=bootcheck",
    "recoverycmd=bootcheck recovery",
    "bootargs=console=ttyS0,115200 androidboot.console=ttyS0 init=/init root=/dev/ram rw rootwait security=selinux platform=sn SD_CONFIG=2 tee_mode=optee pm_path=/tvconfig/config/PM.bin loop.max_part=7",
    "WDT_ENABLE=1",
    "MAP_TYPE=MI",
    "MI_MAP_PARTITION=tvconfig",
    "MI_MAP_PATH=config/MMAP_MI.h",
    "MI_KERNEL_POOL1_ADR=0x20200000",
    "MI_KERNEL_POOL1_LEN=0x20600000",
    "devicestate=lock",
    NULL,
};

uint32_t env_storage_addr(void)
{
    return (uint32_t)(uintptr_t)&g_env;
}

uint32_t env_crc32(void)
{
    return crc32_calc(0U, g_env.data, ENV_DATA_SIZE);
}

size_t env_used_bytes(void)
{
    size_t i = 0U;
    while (i + 1U < ENV_DATA_SIZE) {
        if (g_env.data[i] == '\0' && g_env.data[i + 1U] == '\0') {
            return i + 2U;
        }
        i++;
    }
    return ENV_DATA_SIZE;
}

void env_init_defaults(void)
{
    size_t off = 0U;
    int i;

    memset(&g_env, 0, sizeof(g_env));
    for (i = 0; g_default_env[i] != NULL; ++i) {
        size_t len = strlen(g_default_env[i]);
        if (off + len + 2U >= ENV_DATA_SIZE) {
            break;
        }
        memcpy(&g_env.data[off], g_default_env[i], len + 1U);
        off += len + 1U;
    }
    g_env.data[off] = '\0';
    g_env.crc = env_crc32();
    g_gd.env_addr = env_storage_addr();
    g_gd.env_valid = 1U;
}

static uint8_t *env_find_entry(const char *name)
{
    size_t nlen = strlen(name);
    size_t off = 0U;

    while (off < ENV_DATA_SIZE && g_env.data[off] != '\0') {
        char *cur = (char *)&g_env.data[off];
        if (strncmp(cur, name, nlen) == 0 && cur[nlen] == '=') {
            return &g_env.data[off];
        }
        off += strlen(cur) + 1U;
    }
    return NULL;
}

const char *env_get(const char *name)
{
    uint8_t *e = env_find_entry(name);
    if (!e) {
        return NULL;
    }
    return strchr((const char *)e, '=') + 1;
}

int env_del(const char *name)
{
    uint8_t *e = env_find_entry(name);
    size_t elen, tail_off, used;

    if (!e) {
        return -1;
    }
    elen = strlen((const char *)e) + 1U;
    tail_off = (size_t)(e - g_env.data);
    used = env_used_bytes();
    if (tail_off + elen < used) {
        memmove(e, e + elen, used - (tail_off + elen));
    }
    memset(g_env.data + used - elen, 0, elen);
    g_env.crc = env_crc32();
    return 0;
}

int env_set(const char *name, const char *val)
{
    size_t nlen, vlen, used, insert_at;

    if (!name || name[0] == '\0' || strchr(name, '=') != NULL) {
        return -1;
    }
    if (!val || val[0] == '\0') {
        return env_del(name);
    }
    (void)env_del(name);

    nlen = strlen(name);
    vlen = strlen(val);
    used = env_used_bytes();
    insert_at = (used >= 2U) ? (used - 1U) : 0U;
    if (used == 2U && g_env.data[0] == '\0') {
        insert_at = 0U;
    }
    if (insert_at + nlen + 1U + vlen + 2U > ENV_DATA_SIZE) {
        return -1;
    }

    memcpy(&g_env.data[insert_at], name, nlen);
    g_env.data[insert_at + nlen] = '=';
    memcpy(&g_env.data[insert_at + nlen + 1U], val, vlen);
    g_env.data[insert_at + nlen + 1U + vlen] = '\0';
    g_env.data[insert_at + nlen + 1U + vlen + 1U] = '\0';
    g_env.crc = env_crc32();
    return 0;
}

static int token_matches_key(const char *tok, size_t tlen, const char *key, size_t klen)
{
    if (tlen == klen && strncmp(tok, key, klen) == 0) {
        return 1;
    }
    if (tlen > klen && strncmp(tok, key, klen) == 0 && tok[klen] == '=') {
        return 1;
    }
    return 0;
}

int env_bootargs_del(const char *key)
{
    const char *cur = env_get("bootargs");
    char out[1024];
    size_t klen, pos = 0U;

    if (!key || key[0] == '\0' || !cur) {
        return -1;
    }
    klen = strlen(key);
    while (*cur != '\0') {
        const char *tok;
        size_t tlen = 0U;
        while (*cur == ' ' || *cur == '\t') cur++;
        if (*cur == '\0') break;
        tok = cur;
        while (*cur != '\0' && *cur != ' ' && *cur != '\t') {
            cur++;
            tlen++;
        }
        if (!token_matches_key(tok, tlen, key, klen)) {
            if (pos > 0U && pos + 1U < sizeof(out)) {
                out[pos++] = ' ';
            }
            if (pos + tlen < sizeof(out)) {
                memcpy(&out[pos], tok, tlen);
                pos += tlen;
            }
        }
    }
    out[pos] = '\0';
    return env_set("bootargs", out);
}

int env_bootargs_add(const char *key, const char *val)
{
    char out[1024];
    const char *cur;
    size_t pos = 0U, klen, vlen;

    if (!key || key[0] == '\0') {
        return -1;
    }
    (void)env_bootargs_del(key);
    cur = env_get("bootargs");
    if (cur && cur[0] != '\0') {
        size_t clen = strlen(cur);
        if (clen >= sizeof(out) - 2U) clen = sizeof(out) - 2U;
        memcpy(out, cur, clen);
        pos = clen;
        out[pos++] = ' ';
    }
    klen = strlen(key);
    if (pos + klen + 1U >= sizeof(out)) {
        return -1;
    }
    memcpy(&out[pos], key, klen);
    pos += klen;
    if (val && val[0] != '\0') {
        vlen = strlen(val);
        if (pos + 1U + vlen + 1U >= sizeof(out)) {
            return -1;
        }
        out[pos++] = '=';
        memcpy(&out[pos], val, vlen);
        pos += vlen;
    }
    out[pos] = '\0';
    return env_set("bootargs", out);
}

void env_print_all(void)
{
    size_t off = 0U;

    while (off < ENV_DATA_SIZE && g_env.data[off] != '\0') {
        const char *s = (const char *)&g_env.data[off];
        kprintf("%s\n", s);
        off += strlen(s) + 1U;
    }
}

int env_save(uint32_t dst_addr)
{
    g_env.crc = env_crc32();
    memcpy((void *)(uintptr_t)dst_addr, &g_env, sizeof(g_env));
    return 0;
}

int env_load(uint32_t src_addr)
{
    const env_image_t *img = (const env_image_t *)(uintptr_t)src_addr;
    uint32_t calc = crc32_calc(0U, img->data, ENV_DATA_SIZE);

    if (calc != img->crc) {
        return -1;
    }
    memcpy(&g_env, img, sizeof(g_env));
    g_gd.env_valid = 1U;
    return 0;
}

int env_save_emmc(void)
{
    uint32_t lba = 0U, blks = 0U;
    uint32_t env_blks = CONFIG_ENV_SIZE >> 9;

    if (mmc_lookup_part("MPOOL", &lba, &blks) != 0 || blks < env_blks * 2U) {
        return -1;
    }
    g_env.crc = env_crc32();
    if (mmc_write(lba + blks - env_blks * 2U, env_blks, &g_env) != 0) {
        return -1;
    }
    if (mmc_write(lba + blks - env_blks, env_blks, &g_env) != 0) {
        return -1;
    }
    kprintf("env saved to MPOOL (pri=0x%x bak=0x%x crc=0x%08x)\n",
            lba + blks - env_blks * 2U, lba + blks - env_blks, g_env.crc);
    return 0;
}

int env_load_emmc(void)
{
    static env_image_t tmp;
    uint32_t lba = 0U, blks = 0U;
    uint32_t env_blks = CONFIG_ENV_SIZE >> 9;
    uint32_t pri_lba, bak_lba;

    if (mmc_lookup_part("MPOOL", &lba, &blks) != 0 || blks < env_blks * 2U) {
        return -1;
    }
    pri_lba = lba + blks - env_blks * 2U;
    bak_lba = lba + blks - env_blks;

    if (mmc_read(pri_lba, env_blks, &tmp) == 0 &&
        crc32_calc(0U, tmp.data, ENV_DATA_SIZE) == tmp.crc) {
        memcpy(&g_env, &tmp, sizeof(g_env));
        g_gd.env_valid = 1U;
        kprintf("env loaded from MPOOL primary (crc=0x%08x)\n", g_env.crc);
        return 0;
    }
    if (mmc_read(bak_lba, env_blks, &tmp) == 0 &&
        crc32_calc(0U, tmp.data, ENV_DATA_SIZE) == tmp.crc) {
        memcpy(&g_env, &tmp, sizeof(g_env));
        g_gd.env_valid = 1U;
        kprintf("env loaded from MPOOL backup (crc=0x%08x)\n", g_env.crc);
        return 0;
    }
    return -1;
}
