#include "ext4.h"
#include "mmc.h"
#include "libc.h"
#include "mt5867_drivers.h"

#define EXT4_SUPER_MAGIC        0xEF53U
#define EXT4_EXTENTS_FL         0x00080000UL
#define EXT4_EXT_MAGIC          0xF30AU
#define EXT4_ROOT_INO           2U
#define EXT4_MAX_BLK_SIZE       4096U

typedef struct __attribute__((packed)) {
    uint16_t mode;
    uint16_t uid;
    uint32_t size_lo;
    uint32_t atime;
    uint32_t ctime;
    uint32_t mtime;
    uint32_t dtime;
    uint16_t gid;
    uint16_t links_count;
    uint32_t blocks_lo;
    uint32_t flags;
    uint32_t osd1;
    uint32_t i_block[15];
    uint32_t generation;
    uint32_t file_acl_lo;
    uint32_t size_hi;
    uint32_t obso_faddr;
    uint8_t  osd2[12];
} ext4_inode_t;

typedef struct __attribute__((packed)) {
    uint16_t eh_magic;
    uint16_t eh_entries;
    uint16_t eh_max;
    uint16_t eh_depth;
    uint32_t eh_generation;
} ext4_ext_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t ei_block;
    uint32_t ei_leaf_lo;
    uint16_t ei_leaf_hi;
    uint16_t ei_unused;
} ext4_ext_idx_t;

typedef struct __attribute__((packed)) {
    uint32_t ee_block;
    uint16_t ee_len;
    uint16_t ee_start_hi;
    uint32_t ee_start_lo;
} ext4_ext_leaf_t;

typedef struct __attribute__((packed)) {
    uint32_t inode;
    uint16_t rec_len;
    uint8_t  name_len;
    uint8_t  file_type;
} ext4_dirent_t;

typedef struct {
    int      mounted;
    uint32_t part_lba;
    uint32_t block_size;
    uint32_t blocks_per_group;
    uint32_t inodes_per_group;
    uint32_t inode_size;
    uint32_t desc_size;
    uint32_t inodes_count;
    uint32_t blocks_count;
    uint32_t bgd_start_blk;
} ext4_fs_t;

static ext4_fs_t g_fs;
static uint8_t   g_blk_buf[EXT4_MAX_BLK_SIZE];
static uint8_t   g_ext_buf[EXT4_MAX_BLK_SIZE];

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int ext4_read_block(uint32_t fs_blk, uint8_t *dst)
{
    uint32_t secs_per_blk = g_fs.block_size >> 9;
    return mmc_read(g_fs.part_lba + fs_blk * secs_per_blk, secs_per_blk, dst);
}

int ext4_mount(uint32_t part_start_lba)
{
    uint8_t sb[1024];
    uint16_t magic, ino_sz, desc_sz;
    uint32_t log_blk, incompat, rev;

    memset(&g_fs, 0, sizeof(g_fs));
    if (mmc_read(part_start_lba + 2U, 2U, sb) != 0) {
        return -1;
    }

    magic = rd_le16(&sb[0x38]);
    if (magic != EXT4_SUPER_MAGIC) {
        kprintf("ext4: bad magic 0x%04x at lba=%u\n", (uint32_t)magic, part_start_lba);
        return -1;
    }

    log_blk = rd_le32(&sb[0x18]);
    if (log_blk > 2U) {
        return -1;
    }

    g_fs.part_lba = part_start_lba;
    g_fs.block_size = 1024U << log_blk;
    g_fs.inodes_count = rd_le32(&sb[0x00]);
    g_fs.blocks_count = rd_le32(&sb[0x04]);
    g_fs.blocks_per_group = rd_le32(&sb[0x20]);
    g_fs.inodes_per_group = rd_le32(&sb[0x28]);
    rev = rd_le32(&sb[0x4C]);
    ino_sz = (rev >= 1U) ? rd_le16(&sb[0x58]) : 128U;
    if (ino_sz < 128U) ino_sz = 128U;
    g_fs.inode_size = ino_sz;

    incompat = rd_le32(&sb[0x60]);
    desc_sz = (incompat & 0x80U) ? rd_le16(&sb[0xFE]) : 32U;
    if (desc_sz < 32U) desc_sz = 32U;
    g_fs.desc_size = desc_sz;
    g_fs.bgd_start_blk = (g_fs.block_size == 1024U) ? 2U : 1U;
    g_fs.mounted = 1;

    kprintf("ext4 mounted lba=%u blk=%u inodes=%u blocks=%u ino_sz=%u\n",
            part_start_lba, g_fs.block_size, g_fs.inodes_count,
            g_fs.blocks_count, g_fs.inode_size);
    return 0;
}

static int ext4_read_inode(uint32_t ino, ext4_inode_t *out)
{
    uint32_t grp, idx, bgd_off, bgd_blk, bgd_in_blk;
    uint32_t itbl_blk, ino_off, ino_blk, ino_in_blk;

    if (!g_fs.mounted || ino == 0U || ino > g_fs.inodes_count || !out) {
        return -1;
    }

    grp = (ino - 1U) / g_fs.inodes_per_group;
    idx = (ino - 1U) % g_fs.inodes_per_group;

    bgd_off = grp * g_fs.desc_size;
    bgd_blk = g_fs.bgd_start_blk + (bgd_off / g_fs.block_size);
    bgd_in_blk = bgd_off % g_fs.block_size;
    if (ext4_read_block(bgd_blk, g_blk_buf) != 0) {
        return -1;
    }
    itbl_blk = rd_le32(&g_blk_buf[bgd_in_blk + 8U]);

    ino_off = idx * g_fs.inode_size;
    ino_blk = itbl_blk + (ino_off / g_fs.block_size);
    ino_in_blk = ino_off % g_fs.block_size;
    if (ext4_read_block(ino_blk, g_blk_buf) != 0) {
        return -1;
    }
    memcpy(out, &g_blk_buf[ino_in_blk], sizeof(ext4_inode_t));
    return 0;
}

static int ext4_map_extent(const uint8_t *node_bytes, uint32_t lblk, uint32_t *out_pblk)
{
    const ext4_ext_hdr_t *eh = (const ext4_ext_hdr_t *)node_bytes;
    uint16_t i;

    if (eh->eh_magic != EXT4_EXT_MAGIC) {
        return -1;
    }

    if (eh->eh_depth == 0U) {
        const ext4_ext_leaf_t *leaves = (const ext4_ext_leaf_t *)(eh + 1);
        for (i = 0U; i < eh->eh_entries; ++i) {
            uint32_t len = (uint32_t)(leaves[i].ee_len & 0x7FFFU);
            if (lblk >= leaves[i].ee_block && lblk < leaves[i].ee_block + len) {
                *out_pblk = leaves[i].ee_start_lo + (lblk - leaves[i].ee_block);
                return 0;
            }
        }
        *out_pblk = 0U;
        return 0;
    } else {
        const ext4_ext_idx_t *idxs = (const ext4_ext_idx_t *)(eh + 1);
        uint32_t next_blk = 0U;
        for (i = 0U; i < eh->eh_entries; ++i) {
            if (lblk >= idxs[i].ei_block) {
                next_blk = idxs[i].ei_leaf_lo;
            } else {
                break;
            }
        }
        if (next_blk == 0U || ext4_read_block(next_blk, g_ext_buf) != 0) {
            return -1;
        }
        return ext4_map_extent(g_ext_buf, lblk, out_pblk);
    }
}

static int ext4_map_block(const ext4_inode_t *inode, uint32_t lblk, uint32_t *out_pblk)
{
    if (inode->flags & EXT4_EXTENTS_FL) {
        return ext4_map_extent((const uint8_t *)inode->i_block, lblk, out_pblk);
    }

    if (lblk < 12U) {
        *out_pblk = inode->i_block[lblk];
        return 0;
    }
    lblk -= 12U;
    if (lblk < (g_fs.block_size >> 2)) {
        if (inode->i_block[12] == 0U) {
            *out_pblk = 0U;
            return 0;
        }
        if (ext4_read_block(inode->i_block[12], g_ext_buf) != 0) {
            return -1;
        }
        *out_pblk = rd_le32(&g_ext_buf[lblk * 4U]);
        return 0;
    }
    return -1;
}

static int ext4_dir_find(const ext4_inode_t *dir, const char *name, uint32_t name_len, uint32_t *out_ino)
{
    uint32_t num_blks = (dir->size_lo + g_fs.block_size - 1U) / g_fs.block_size;
    uint32_t lb;

    for (lb = 0U; lb < num_blks; ++lb) {
        uint32_t pblk = 0U, off = 0U;
        if (ext4_map_block(dir, lb, &pblk) != 0 || pblk == 0U) {
            continue;
        }
        if (ext4_read_block(pblk, g_blk_buf) != 0) {
            return -1;
        }
        while (off + sizeof(ext4_dirent_t) <= g_fs.block_size) {
            const ext4_dirent_t *de = (const ext4_dirent_t *)&g_blk_buf[off];
            if (de->rec_len < 8U || off + de->rec_len > g_fs.block_size) {
                break;
            }
            if (de->inode != 0U && de->name_len == name_len &&
                memcmp(&g_blk_buf[off + 8U], name, name_len) == 0) {
                *out_ino = de->inode;
                return 0;
            }
            off += de->rec_len;
        }
    }
    return -1;
}

static int ext4_lookup_path(const char *path, uint32_t *out_ino)
{
    uint32_t cur_ino = EXT4_ROOT_INO;
    const char *p = path;

    if (!g_fs.mounted) {
        return -1;
    }
    if (!p || p[0] == '\0') {
        *out_ino = cur_ino;
        return 0;
    }

    while (*p != '\0') {
        const char *seg;
        uint32_t slen = 0U;
        ext4_inode_t dir;

        while (*p == '/') p++;
        if (*p == '\0') break;
        seg = p;
        while (*p != '\0' && *p != '/') {
            p++;
            slen++;
        }
        if (ext4_read_inode(cur_ino, &dir) != 0) {
            return -1;
        }
        if ((dir.mode & 0xF000U) != 0x4000U) {
            return -1;
        }
        if (ext4_dir_find(&dir, seg, slen, &cur_ino) != 0) {
            return -1;
        }
    }
    *out_ino = cur_ino;
    return 0;
}

int ext4_ls(const char *path)
{
    uint32_t ino = EXT4_ROOT_INO;
    ext4_inode_t dir;
    uint32_t num_blks, lb;

    if (ext4_lookup_path(path ? path : "/", &ino) != 0) {
        kprintf("ext4ls: not found: %s\n", path ? path : "/");
        return -1;
    }
    if (ext4_read_inode(ino, &dir) != 0 || (dir.mode & 0xF000U) != 0x4000U) {
        kprintf("ext4ls: not a directory\n");
        return -1;
    }

    num_blks = (dir.size_lo + g_fs.block_size - 1U) / g_fs.block_size;
    for (lb = 0U; lb < num_blks; ++lb) {
        uint32_t pblk = 0U, off = 0U;
        if (ext4_map_block(&dir, lb, &pblk) != 0 || pblk == 0U) {
            continue;
        }
        if (ext4_read_block(pblk, g_blk_buf) != 0) {
            return -1;
        }
        while (off + sizeof(ext4_dirent_t) <= g_fs.block_size) {
            const ext4_dirent_t *de = (const ext4_dirent_t *)&g_blk_buf[off];
            char name[128];
            uint32_t nlen;
            if (de->rec_len < 8U || off + de->rec_len > g_fs.block_size) {
                break;
            }
            if (de->inode != 0U) {
                nlen = de->name_len;
                if (nlen >= sizeof(name)) nlen = sizeof(name) - 1U;
                memcpy(name, &g_blk_buf[off + 8U], nlen);
                name[nlen] = '\0';
                kprintf("  %-5s ino=%-5u %s\n",
                        (de->file_type == 2U) ? "<DIR>" : "<REG>",
                        de->inode, name);
            }
            off += de->rec_len;
        }
    }
    return 0;
}

int ext4_filesize(const char *path, uint32_t *out_size)
{
    uint32_t ino;
    ext4_inode_t inode;

    if (!path || ext4_lookup_path(path, &ino) != 0) {
        return -1;
    }
    if (ext4_read_inode(ino, &inode) != 0) {
        return -1;
    }
    if (out_size) {
        *out_size = inode.size_lo;
    }
    return 0;
}

int ext4_load(const char *path, uint32_t dst_addr, uint32_t max_bytes, uint32_t *out_bytes)
{
    uint32_t ino, to_read, done = 0U, lb = 0U;
    ext4_inode_t inode;

    if (!path || ext4_lookup_path(path, &ino) != 0) {
        kprintf("ext4load: not found: %s\n", path ? path : "");
        return -1;
    }
    if (ext4_read_inode(ino, &inode) != 0) {
        return -1;
    }
    to_read = inode.size_lo;
    if (max_bytes > 0U && to_read > max_bytes) {
        to_read = max_bytes;
    }

    while (done < to_read) {
        uint32_t pblk = 0U;
        uint32_t chunk = to_read - done;
        if (chunk > g_fs.block_size) chunk = g_fs.block_size;

        if (ext4_map_block(&inode, lb, &pblk) != 0) {
            return -1;
        }
        if (pblk == 0U) {
            memset((void *)(uintptr_t)(dst_addr + done), 0, chunk);
        } else {
            if (ext4_read_block(pblk, g_blk_buf) != 0) {
                return -1;
            }
            memcpy((void *)(uintptr_t)(dst_addr + done), g_blk_buf, chunk);
        }
        done += chunk;
        lb++;
    }

    if (out_bytes) {
        *out_bytes = done;
    }
    kprintf("ext4load %s -> 0x%08x (%u bytes)\n", path, dst_addr, done);
    return 0;
}
