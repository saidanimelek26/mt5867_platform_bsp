#ifndef MT5867_IMAGE_H
#define MT5867_IMAGE_H

#include <stdint.h>

#define ANDROID_BOOT_MAGIC       "ANDROID!"
#define ANDROID_BOOT_MAGIC_SIZE  8U
#define UIMAGE_MAGIC             0x27051956UL
#define ZIMAGE_MAGIC             0x016F2818UL
#define FDT_MAGIC                0xD00DFEEDUL
#define DT_TABLE_MAGIC           0xD7B7AB1EUL
#define MBOOT_CHUNK_MAGIC        0x0000B007UL

typedef struct {
    uint32_t magic;
    uint32_t total_size;
    uint32_t header_size;
    uint32_t dt_entry_size;
    uint32_t dt_entry_count;
    uint32_t dt_entries_offset;
    uint32_t page_size;
    uint32_t version;
} dt_table_header_t;

typedef struct {
    uint32_t dt_size;
    uint32_t dt_offset;
    uint32_t id;
    uint32_t rev;
    uint32_t custom[4];
} dt_table_entry_t;

typedef struct {
    uint8_t  magic[8];
    uint32_t kernel_size;
    uint32_t kernel_addr;
    uint32_t ramdisk_size;
    uint32_t ramdisk_addr;
    uint32_t second_size;
    uint32_t second_addr;
    uint32_t tags_addr;
    uint32_t page_size;
    uint32_t header_version;
    uint32_t os_version;
    uint8_t  name[16];
    uint8_t  cmdline[512];
    uint32_t id[8];
    uint8_t  extra_cmdline[1024];
    uint32_t recovery_dtbo_size;
    uint64_t recovery_dtbo_offset;
    uint32_t header_size;
    uint32_t dtb_size;
    uint64_t dtb_addr;
} __attribute__((packed)) android_boot_img_hdr_t;

typedef struct {
    uint32_t ih_magic;
    uint32_t ih_hcrc;
    uint32_t ih_time;
    uint32_t ih_size;
    uint32_t ih_load;
    uint32_t ih_ep;
    uint32_t ih_dcrc;
    uint8_t  ih_os;
    uint8_t  ih_arch;
    uint8_t  ih_type;
    uint8_t  ih_comp;
    uint8_t  ih_name[32];
} __attribute__((packed)) uimage_hdr_t;

typedef struct {
    uint32_t magic;
    uint32_t totalsize;
    uint32_t off_dt_struct;
    uint32_t off_dt_strings;
    uint32_t off_mem_rsvmap;
    uint32_t version;
    uint32_t last_comp_version;
    uint32_t boot_cpuid_phys;
    uint32_t size_dt_strings;
    uint32_t size_dt_struct;
} fdt_header_t;

uint32_t android_boot_total_size(const android_boot_img_hdr_t *h);
int      android_boot_inspect(uint32_t addr);
int      android_boot_execute(uint32_t addr, int dry_run);
int      fdt_inspect(uint32_t addr);
int      fdt_ls(uint32_t addr);
int      fdt_get_root_prop_str(uint32_t addr, const char *prop_name, char *out, uint32_t out_len);
int      fdt_get_node_prop_str(uint32_t addr, const char *node_name, const char *prop_name,
                               char *out, uint32_t out_len);
int      fdt_patch_chosen(uint32_t addr, uint32_t buf_cap, const char *bootargs,
                          uint32_t initrd_start, uint32_t initrd_end);
int      fdt_add_memory_node(uint32_t addr, uint32_t buf_cap, uint32_t base, uint32_t size);
int      mboot_hdr_inspect(uint32_t addr);
uint32_t boot_go(uint32_t addr);

#endif /* MT5867_IMAGE_H */
