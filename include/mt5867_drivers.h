#ifndef MT5867_DRIVERS_H
#define MT5867_DRIVERS_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t flags;
    uint32_t baudrate;
    uint32_t have_console;
    uint32_t env_addr;
    uint32_t env_valid;
    uint32_t ram_size;
    uint32_t mboot_dram_pool;
    uint32_t relocaddr;
    uint32_t irq_sp;
    uint32_t boot_ms;
    uint32_t wakeup_flag;
    uint32_t l1_ttb_addr;
    uint32_t heap_start;
    uint32_t heap_size;
    const char *board_name;
    const char *soc_name;
} mt5867_gd_t;

extern mt5867_gd_t g_gd;

void     mt5867_gic_init(void);
void     mt5867_exception_dump(uint32_t exc_id, const uint32_t *regs);

int      mt5867_timer_init(void);
void     mt5867_timer1_init(void);
uint32_t mt5867_timer0_ticks(void);
uint32_t mt5867_timer_get_ticks(void);
uint32_t mt5867_timer_get_ms(void);
void     mt5867_udelay(uint32_t usec);
void     mt5867_mdelay(uint32_t msec);

void     mt5867_wdt_enable(uint32_t timeout_sec);
void     mt5867_wdt_disable(void);
void     mt5867_wdt_kick(void);
int      mt5867_wdt_is_enabled(void);
int      mt5867_wdt_reset_flag(void);
void     mt5867_wdt_clear_flag(void);
uint32_t mt5867_wdt_get_raw_ticks(void);
void     mt5867_sw_reset(void);

int      mt5867_serial_init(void);
void     mt5867_serial_putc_raw(char c);
void     mt5867_serial_putc(char c);
void     mt5867_serial_puts(const char *s);
int      mt5867_serial_tstc(void);
int      mt5867_serial_getc(void);
size_t   mt5867_serial_readline(char *buf, size_t max_len);
void     mt5867_serial_flush(void);
void     mt5867_serial_disable_pad(void);
int      kprintf(const char *fmt, ...);

void     mt5867_miu_flush_pipe(void);
void     mt5867_dma_sync_to_dev(uint32_t addr, uint32_t len);
void     mt5867_dma_sync_from_dev(uint32_t addr, uint32_t len);
uint32_t mt5867_pa_to_miu_bus(uint32_t phys_addr);
void     mt5867_cleanup_before_linux(void);
uint16_t mt5867_get_chip_id(void);
uint8_t  mt5867_get_chip_ver(void);
uint8_t  mt5867_get_chip_rev(void);
void     mt5867_clk_dump(void);
void     mt5867_emac_ephy_hw_init(void);

uint16_t mt5867_str_get_flag(void);
int      mt5867_str_check(uint32_t *out_resume_entry);
uint8_t  mt5867_wakeup_get_src(void);
void     mt5867_pm51_set_enable(void);
void     mt5867_pm51_boot(uint32_t miu_off);
void     mt5867_pm_dump(void);

uint8_t  mt5867_sar_get_adc(uint32_t ch);

int      mt5867_gpio_set_input(uint32_t pin);
int      mt5867_gpio_set_output(uint32_t pin, int level);
int      mt5867_gpio_get_dir(uint32_t pin);
int      mt5867_gpio_get_val(uint32_t pin);

int      mt5867_i2c_config(uint32_t scl_pin, uint32_t sda_pin, uint32_t half_period_us);
int      mt5867_i2c_probe(uint8_t addr7);
int      mt5867_i2c_read_reg(uint8_t addr7, uint8_t reg, uint8_t *buf, uint32_t len);
int      mt5867_i2c_write_reg(uint8_t addr7, uint8_t reg, uint8_t val);

uint32_t mt5867_emac_read32(uint32_t reg_off);
void     mt5867_emac_write32(uint32_t reg_off, uint32_t val);
void     mt5867_emac_set_mac_addr(uint32_t slot, const uint8_t mac[6]);
void     mt5867_emac_get_mac_addr(uint8_t out_mac[6]);
void     mt5867_emac_mdio_enable(void);
int      mt5867_emac_phy_read(uint8_t phy_addr, uint8_t reg, uint16_t *out_val);
int      mt5867_emac_phy_write(uint8_t phy_addr, uint8_t reg, uint16_t val);
int      mt5867_emac_phy_autoneg(uint8_t phy_addr, uint32_t *speed_mbps, int *full_duplex);
void     mt5867_emac_init_regs(uint32_t rbqp_phys, const uint8_t mac[6], int loopback);
int      mt5867_emac_ring_init(uint32_t mem_base, const uint8_t mac[6], int loopback);
int      mt5867_emac_is_up(void);
int      mt5867_emac_tx_submit(uint32_t buf_phys, uint32_t len);
int      mt5867_emac_send(const void *frame, uint32_t len);
int      mt5867_emac_recv(void *out_frame, uint32_t max_len);
int      mt5867_emac_bist(uint32_t count);
void     mt5867_emac_dump(uint8_t phy_addr);
void     mt5867_emac_dump_full(uint8_t phy_addr);

uint16_t mt5867_fcie_read_reg(uint32_t off);
void     mt5867_fcie_mask_ctrl_bits(void);
void     mt5867_fcie_set_mode_bits(int enable);
void     mt5867_fcie_clear_events(void);
void     mt5867_fcie_pads_switch_bypass(void);
void     mt5867_fcie_clock_setting(uint8_t clk_param);
void     mt5867_fcie_platform_init(void);
int      mt5867_fcie_reset(void);
int      mt5867_fcie_cifd_read(uint8_t *buf, uint32_t bytes);
int      mt5867_fcie_cifd_write(const uint8_t *buf, uint32_t bytes);
int      mt5867_fcie_send_cmd(uint16_t sd_mode, uint16_t sd_ctrl, uint32_t arg,
                              uint8_t cmd_idx, uint8_t rsp_bytes, uint8_t *rsp_buf);
int      mt5867_fcie_read_ext_csd(uint8_t out_ext_csd[512]);
int      mt5867_fcie_switch(uint8_t index, uint8_t value);
int      mt5867_fcie_card_init(uint32_t *out_blocks);
int      mt5867_fcie_read_blocks(uint32_t lba, uint32_t count, void *buf);
int      mt5867_fcie_write_blocks(uint32_t lba, uint32_t count, const void *buf);
void     mt5867_fcie_print_card_info(void);

int      mt5867_osd_create(uint32_t fb_addr, uint32_t width, uint32_t height);
int      mt5867_osd_draw_pixel(uint32_t x, uint32_t y, uint32_t argb);
int      mt5867_osd_draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t argb);
int      mt5867_osd_draw_progress(uint32_t pct);
int      mt5867_jpeg_inspect(uint32_t addr, uint32_t max_len);

int      mt5867_ir_read_key(uint8_t *out_key);
void     mt5867_ir_dump(void);
int      mt5867_pwm_config(uint32_t ch, uint16_t period, uint16_t duty);
void     mt5867_pwm_dump(uint32_t ch);

void     mt5867_mmu_build_l1_table(uint32_t *ttb, uint32_t reloc_base,
                                   uint32_t dram_base, uint32_t dram_size);
void     set_irq_stack(uint32_t sp_irq);
void     dcache_invalidate_enable(void);
void     dcache_clean_range(uint32_t start, uint32_t end);
void     dcache_inv_range(uint32_t start, uint32_t end);
void     v7_flush_dcache_all(void);
void     cpu_disable_caches_mmu(void);
void     mmu_enable_l1(uint32_t ttb_addr);
uint32_t cpu_read_midr(void);
uint32_t cpu_read_mpidr(void);
uint32_t cpu_read_sctlr(void);
uint32_t cpu_read_dfsr(void);
uint32_t cpu_read_dfar(void);
uint32_t cpu_read_ifsr(void);
uint32_t cpu_read_ifar(void);
uint32_t cpu_read_cpsr(void);
uint32_t psci_smc_call(uint32_t fid, uint32_t a1, uint32_t a2, uint32_t a3);
void     relocate_apply_table(uint32_t rel_start, uint32_t rel_end,
                              uint32_t dynsym_addr, uint32_t link_base,
                              uint32_t load_base);

#endif /* MT5867_DRIVERS_H */
