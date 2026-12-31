#include "shell.h"
#include "mt5867_config.h"
#include "mt5867_mmap.h"
#include "mt5867_mmap_table.h"
#include "mt5867_riu.h"
#include "mt5867_drivers.h"
#include "libc.h"
#include "lz4.h"
#include "env.h"
#include "mmc.h"
#include "gpt.h"
#include "sparse.h"
#include "bcb.h"
#include "ext4.h"
#include "net.h"
#include "xmodem.h"
#include "image.h"
#include "boot.h"

static int g_should_quit;

static int parse_hex_byte_mac(const char *s, uint8_t mac[6])
{
    int i;
    for (i = 0; i < 6; ++i) {
        const char *end = NULL;
        uint32_t v = strtoul(s, &end, 16);
        if (end == s || v > 0xFFU) {
            return -1;
        }
        mac[i] = (uint8_t)v;
        if (i < 5) {
            if (*end != ':') return -1;
            s = end + 1;
        }
    }
    return 0;
}

static int expand_vars(const char *in, char *out, size_t out_sz)
{
    size_t pos = 0U;

    while (*in != '\0' && pos + 1U < out_sz) {
        if (*in == '$') {
            char name[32];
            size_t n = 0U;
            const char *val;
            in++;
            if (*in == '{' || *in == '(') {
                char close = (*in == '{') ? '}' : ')';
                in++;
                while (*in && *in != close && n + 1U < sizeof(name)) {
                    name[n++] = *in++;
                }
                if (*in == close) in++;
            } else {
                while (((*in >= 'a' && *in <= 'z') || (*in >= 'A' && *in <= 'Z') ||
                        (*in >= '0' && *in <= '9') || *in == '_') &&
                       n + 1U < sizeof(name)) {
                    name[n++] = *in++;
                }
            }
            name[n] = '\0';
            val = env_get(name);
            if (val) {
                while (*val && pos + 1U < out_sz) {
                    out[pos++] = *val++;
                }
            }
        } else {
            out[pos++] = *in++;
        }
    }
    out[pos] = '\0';
    return 0;
}

static int split_args(char *line, const char *argv[], int max_args)
{
    int argc = 0;
    while (*line && argc < max_args) {
        while (*line == ' ' || *line == '\t') line++;
        if (*line == '\0') break;
        argv[argc++] = line;
        while (*line && *line != ' ' && *line != '\t') line++;
        if (*line) *line++ = '\0';
    }
    return argc;
}

static int cmd_help(int argc, const char *const argv[]);

static int cmd_version(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    kprintf("MT5867 BSP %s (ref U-Boot 2011.06 / %s)\n",
            MT5867_BSP_VERSION, MT5867_FW_REF);
    return 0;
}

static int cmd_bdinfo(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    kprintf("SoC:      %s\n", g_gd.soc_name);
    kprintf("Board:    %s\n", g_gd.board_name);
    kprintf("DRAM:     %u MiB @ 0x%08x (pool %u MiB)\n",
            g_gd.ram_size >> 20, (uint32_t)MT5867_SDRAM_BASE,
            g_gd.mboot_dram_pool >> 20);
    kprintf("UART0:    0x%08x (%u 8N1)\n", (uint32_t)MT5867_UART0_BASE, g_gd.baudrate);
    kprintf("GIC:      GICD=0x%08x GICC=0x%08x\n",
            (uint32_t)MT5867_GICD_BASE, (uint32_t)MT5867_GICC_BASE);
    kprintf("RIU:      0x%08x\n", (uint32_t)MT5867_RIU_BASE);
    kprintf("L1 TTB:   0x%08x\n", g_gd.l1_ttb_addr);
    kprintf("IRQ SP:   0x%08x\n", g_gd.irq_sp);
    kprintf("Env:      0x%08x (%u bytes, crc=0x%08x)\n",
            env_storage_addr(), (uint32_t)env_used_bytes(), env_crc32());
    return 0;
}

static int cmd_memmap(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    mt5867_mmap_dump();
    return 0;
}

static int cmd_get_mmap(int argc, const char *const argv[])
{
    if (argc < 2) {
        mt5867_mmap_dump();
        return 0;
    }
    {
        const mt5867_mmap_entry_t *e = mt5867_mmap_find(argv[1]);
        if (!e) {
            kprintf("mmap not found: %s\n", argv[1]);
            return -1;
        }
        kprintf("%s: off=0x%08x phys=0x%08x len=0x%08x\n",
                e->name, e->miu_off, (uint32_t)MT5867_SDRAM_BASE + e->miu_off, e->size);
    }
    return 0;
}

static int cmd_m2e(int argc, const char *const argv[])
{
    if (argc < 2) {
        kprintf("usage: m2e <region_name>\n");
        return -1;
    }
    if (mt5867_mmap_export_env(argv[1]) != 0) {
        kprintf("m2e: not found: %s\n", argv[1]);
        return -1;
    }
    return 0;
}

static int cmd_miu(int argc, const char *const argv[])
{
    if (argc >= 2 && strcmp(argv[1], "flush") == 0) {
        mt5867_miu_flush_pipe();
        kprintf("MIU pipe flushed\n");
        return 0;
    }
    mt5867_miu_dump();
    return 0;
}

static int cmd_clk(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    mt5867_clk_dump();
    return 0;
}

static int cmd_pm(int argc, const char *const argv[])
{
    if (argc >= 2 && strcmp(argv[1], "pm51") == 0) {
        mt5867_pm51_set_enable();
        kprintf("PM51 enabled (0x%08x=0x%08x)\n",
                (uint32_t)MT5867_PM51_CTRL_REG, mmio_read32(MT5867_PM51_CTRL_REG));
        return 0;
    }
    mt5867_pm_dump();
    return 0;
}

static int cmd_checkstr(int argc, const char *const argv[])
{
    uint32_t entry = 0U;
    (void)argc; (void)argv;

    if (mt5867_str_check(&entry)) {
        kprintf("STR resume valid: entry=0x%08x\n", entry);
        return 0;
    }
    kprintf("STR inactive (flag=0x%04x)\n", (uint32_t)mt5867_str_get_flag());
    return 0;
}

static int cmd_dcache(int argc, const char *const argv[])
{
    uint32_t addr, len;
    if (argc < 4) {
        kprintf("usage: dcache clean|inv <addr> <len>\n");
        return -1;
    }
    addr = strtoul(argv[2], NULL, 16);
    len = strtoul(argv[3], NULL, 0);
    if (strcmp(argv[1], "clean") == 0) {
        mt5867_dma_sync_to_dev(addr, len);
        kprintf("dcache clean 0x%08x +%u ok\n", addr, len);
    } else if (strcmp(argv[1], "inv") == 0) {
        mt5867_dma_sync_from_dev(addr, len);
        kprintf("dcache inv 0x%08x +%u ok\n", addr, len);
    } else {
        kprintf("usage: dcache clean|inv <addr> <len>\n");
        return -1;
    }
    return 0;
}

static int cmd_cpuinfo(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    kprintf("MIDR=0x%08x MPIDR=0x%08x SCTLR=0x%08x CPSR=0x%08x\n",
            cpu_read_midr(), cpu_read_mpidr(), cpu_read_sctlr(), cpu_read_cpsr());
    return 0;
}

static int cmd_psci(int argc, const char *const argv[])
{
    uint32_t fid = (argc >= 2) ? strtoul(argv[1], NULL, 16) : (uint32_t)MT5867_PSCI_VERSION;
    uint32_t a1 = (argc >= 3) ? strtoul(argv[2], NULL, 16) : 0U;
    uint32_t a2 = (argc >= 4) ? strtoul(argv[3], NULL, 16) : 0U;
    uint32_t a3 = (argc >= 5) ? strtoul(argv[4], NULL, 16) : 0U;
    uint32_t ret = psci_smc_call(fid, a1, a2, a3);

    kprintf("PSCI(0x%08x) -> 0x%08x\n", fid, ret);
    return 0;
}

static int cmd_heap(int argc, const char *const argv[])
{
    uint32_t total = 0U, used = 0U, free_b = 0U, blocks = 0U;
    if (argc >= 2 && strcmp(argv[1], "test") == 0) {
        uint8_t *a = (uint8_t *)kmalloc(128U);
        uint8_t *b = (uint8_t *)kmalloc(256U);
        if (!a || !b) {
            kprintf("heap test alloc failed\n");
            return -1;
        }
        memset(a, 0x5A, 128U);
        memset(b, 0xA5, 256U);
        kfree(a);
        kfree(b);
        heap_stats(&total, &used, &free_b, &blocks);
        kprintf("heap test ok (used=%u blocks=%u)\n", used, blocks);
        return (used == 0U && blocks == 1U) ? 0 : -1;
    }
    heap_stats(&total, &used, &free_b, &blocks);
    kprintf("heap @ 0x%08x total=%u used=%u free=%u blocks=%u\n",
            g_gd.heap_start, total, used, free_b, blocks);
    return 0;
}

static int cmd_timer(int argc, const char *const argv[])
{
    if (argc >= 2 && strcmp(argv[1], "rst") == 0) {
        mt5867_timer1_init();
        kprintf("timer1 reset\n");
        return 0;
    }
    kprintf("ticks=0x%08x ms=%u\n", mt5867_timer_get_ticks(), mt5867_timer_get_ms());
    return 0;
}

static int cmd_udelay(int argc, const char *const argv[])
{
    uint32_t us = (argc >= 2) ? strtoul(argv[1], NULL, 0) : 10U;
    mt5867_udelay(us);
    kprintf("udelay %u us\n", us);
    return 0;
}

static int cmd_sleep(int argc, const char *const argv[])
{
    uint32_t ms = (argc >= 2) ? strtoul(argv[1], NULL, 0) : 1U;
    mt5867_mdelay(ms);
    return 0;
}

static int cmd_wdt(int argc, const char *const argv[])
{
    if (argc < 2 || strcmp(argv[1], "status") == 0) {
        kprintf("WDT en=%d raw=0x%08x rst_flag=%d\n",
                mt5867_wdt_is_enabled(), mt5867_wdt_get_raw_ticks(),
                mt5867_wdt_reset_flag());
    } else if (strcmp(argv[1], "on") == 0) {
        uint32_t sec = (argc >= 3) ? strtoul(argv[2], NULL, 0) : MT5867_WDT_DEFAULT_SEC;
        mt5867_wdt_enable(sec);
        kprintf("WDT on (%us)\n", sec);
    } else if (strcmp(argv[1], "off") == 0) {
        mt5867_wdt_disable();
        kprintf("WDT off\n");
    } else if (strcmp(argv[1], "kick") == 0) {
        mt5867_wdt_kick();
        kprintf("WDT kick\n");
    } else if (strcmp(argv[1], "clr") == 0) {
        mt5867_wdt_clear_flag();
        kprintf("WDT flag cleared\n");
    } else {
        kprintf("usage: wdt [status|on <sec>|off|kick|clr]\n");
        return -1;
    }
    return 0;
}

static int cmd_reset(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    kprintf("resetting...\n");
    mt5867_sw_reset();
    return 0;
}

static int cmd_riu(int argc, const char *const argv[])
{
    uint32_t off;
    if (argc < 3) {
        kprintf("usage: riu r8|r16|w8|w16|bit <off> [arg1] [arg2]\n");
        return -1;
    }
    off = strtoul(argv[2], NULL, 16);
    if (strcmp(argv[1], "r8") == 0) {
        kprintf("0x%06x: 0x%02x\n", off, (uint32_t)mt5867_riu_read8(off));
    } else if (strcmp(argv[1], "r16") == 0) {
        kprintf("0x%06x: 0x%04x\n", off, (uint32_t)mt5867_riu_read16(off));
    } else if (strcmp(argv[1], "w8") == 0 && argc >= 4) {
        uint8_t val = (uint8_t)strtoul(argv[3], NULL, 16);
        mt5867_riu_write8(off, val);
        kprintf("0x%06x <- 0x%02x\n", off, (uint32_t)val);
    } else if (strcmp(argv[1], "w16") == 0 && argc >= 4) {
        uint16_t val = (uint16_t)strtoul(argv[3], NULL, 16);
        mt5867_riu_write16(off, val);
        kprintf("0x%06x <- 0x%04x\n", off, (uint32_t)val);
    } else if (strcmp(argv[1], "bit") == 0 && argc >= 5) {
        uint32_t bit = strtoul(argv[3], NULL, 10);
        int val = (strtoul(argv[4], NULL, 16) != 0U) ? 1 : 0;
        mt5867_riu_write_bit_idx(off, bit, val);
        kprintf("0x%06x bit %u <- %d\n", off, bit, val);
    } else {
        kprintf("usage: riu r8|r16|w8|w16|bit <off> [arg1] [arg2]\n");
        return -1;
    }
    return 0;
}

static int cmd_gpio(int argc, const char *const argv[])
{
    uint32_t pin;
    if (argc < 3) {
        kprintf("usage: gpio inp|get|out <pin> [0|1]\n");
        return -1;
    }
    pin = strtoul(argv[2], NULL, 10);
    if (strcmp(argv[1], "inp") == 0) {
        if (mt5867_gpio_set_input(pin) != 0) {
            kprintf("invalid gpio %u\n", pin);
            return -1;
        }
        kprintf("gpio[%u] inp val=%d\n", pin, mt5867_gpio_get_val(pin));
    } else if (strcmp(argv[1], "get") == 0) {
        int dir = mt5867_gpio_get_dir(pin);
        int val = mt5867_gpio_get_val(pin);
        if (dir < 0) {
            kprintf("invalid gpio %u\n", pin);
            return -1;
        }
        kprintf("gpio[%u] dir=%s val=%d\n", pin, dir ? "in" : "out", val);
    } else if (strcmp(argv[1], "out") == 0 && argc >= 4) {
        int lvl = (argv[3][0] == '1') ? 1 : 0;
        if (mt5867_gpio_set_output(pin, lvl) != 0) {
            kprintf("invalid gpio %u\n", pin);
            return -1;
        }
        kprintf("gpio[%u] out=%d\n", pin, lvl);
    } else {
        kprintf("usage: gpio inp|get|out <pin> [0|1]\n");
        return -1;
    }
    return 0;
}

static int cmd_i2c(int argc, const char *const argv[])
{
    if (argc < 2) {
        kprintf("usage: i2c cfg <scl> <sda>|probe <addr>|read <addr> <reg>|write <addr> <reg> <val>\n");
        return -1;
    }
    if (strcmp(argv[1], "cfg") == 0 && argc >= 4) {
        uint32_t scl = strtoul(argv[2], NULL, 10);
        uint32_t sda = strtoul(argv[3], NULL, 10);
        if (mt5867_i2c_config(scl, sda, 5U) != 0) {
            kprintf("i2c cfg failed\n");
            return -1;
        }
        kprintf("i2c scl=%u sda=%u\n", scl, sda);
    } else if (strcmp(argv[1], "probe") == 0 && argc >= 3) {
        uint8_t addr = (uint8_t)strtoul(argv[2], NULL, 16);
        int rc = mt5867_i2c_probe(addr);
        kprintf("i2c 0x%02x: %s\n", (uint32_t)addr, (rc == 0) ? "ACK" : "NACK");
        return rc;
    } else if (strcmp(argv[1], "read") == 0 && argc >= 4) {
        uint8_t addr = (uint8_t)strtoul(argv[2], NULL, 16);
        uint8_t reg = (uint8_t)strtoul(argv[3], NULL, 16);
        uint8_t v = 0U;
        if (mt5867_i2c_read_reg(addr, reg, &v, 1U) != 0) {
            kprintf("i2c read error\n");
            return -1;
        }
        kprintf("i2c[0x%02x][0x%02x]=0x%02x\n", (uint32_t)addr, (uint32_t)reg, (uint32_t)v);
    } else if (strcmp(argv[1], "write") == 0 && argc >= 5) {
        uint8_t addr = (uint8_t)strtoul(argv[2], NULL, 16);
        uint8_t reg = (uint8_t)strtoul(argv[3], NULL, 16);
        uint8_t val = (uint8_t)strtoul(argv[4], NULL, 16);
        if (mt5867_i2c_write_reg(addr, reg, val) != 0) {
            kprintf("i2c write error\n");
            return -1;
        }
        kprintf("i2c[0x%02x][0x%02x] <- 0x%02x\n", (uint32_t)addr, (uint32_t)reg, (uint32_t)val);
    } else {
        kprintf("usage: i2c cfg|probe|read|write ...\n");
        return -1;
    }
    return 0;
}

static int cmd_sar(int argc, const char *const argv[])
{
    uint32_t ch;
    if (argc < 2) {
        kprintf("usage: sar <ch>\n");
        return -1;
    }
    ch = strtoul(argv[1], NULL, 0);
    kprintf("SAR[%u]=0x%02x\n", ch, (uint32_t)mt5867_sar_get_adc(ch));
    return 0;
}

static int cmd_ir(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    mt5867_ir_dump();
    return 0;
}

static int cmd_pwm(int argc, const char *const argv[])
{
    if (argc >= 5 && strcmp(argv[1], "set") == 0) {
        uint32_t ch = strtoul(argv[2], NULL, 0);
        uint16_t per = (uint16_t)strtoul(argv[3], NULL, 0);
        uint16_t duty = (uint16_t)strtoul(argv[4], NULL, 0);
        if (mt5867_pwm_config(ch, per, duty) != 0) {
            kprintf("pwm bad ch %u\n", ch);
            return -1;
        }
        mt5867_pwm_dump(ch);
        return 0;
    }
    mt5867_pwm_dump((argc >= 2) ? strtoul(argv[1], NULL, 0) : 2U);
    return 0;
}

static int cmd_emac(int argc, const char *const argv[])
{
    if (argc < 2 || strcmp(argv[1], "dump") == 0) {
        uint8_t phy = (argc >= 3) ? (uint8_t)strtoul(argv[2], NULL, 0) : 0U;
        mt5867_emac_dump(phy);
    } else if (strcmp(argv[1], "edump") == 0) {
        uint8_t phy = (argc >= 3) ? (uint8_t)strtoul(argv[2], NULL, 0) : 0U;
        mt5867_emac_dump_full(phy);
    } else if (strcmp(argv[1], "autoneg") == 0) {
        uint8_t phy = (argc >= 3) ? (uint8_t)strtoul(argv[2], NULL, 0) : 2U;
        uint32_t spd = 0U;
        int fd = 0;
        int rc = mt5867_emac_phy_autoneg(phy, &spd, &fd);
        if (rc != 0) {
            kprintf("EMAC0 PHY[%u] autoneg failed (%d)\n", (uint32_t)phy, rc);
            return rc;
        }
        kprintf("EMAC0 PHY[%u] link up: %u Mbps %s\n",
                (uint32_t)phy, spd, fd ? "FD" : "HD");
    } else if (strcmp(argv[1], "ebist") == 0) {
        uint32_t cnt = (argc >= 3) ? strtoul(argv[2], NULL, 0) : 4U;
        return mt5867_emac_bist(cnt);
    } else if (strcmp(argv[1], "init") == 0 || strcmp(argv[1], "ring") == 0) {
        uint8_t mac[6] = { 0x02, 0x58, 0x67, 0x00, 0x00, 0x01 };
        uint32_t base = (uint32_t)MT5867_EMAC_MEM_PHYS;
        int lb = 0;
        const char *env_mac = env_get("ethaddr");
        if (env_mac) (void)parse_hex_byte_mac(env_mac, mac);
        if (strcmp(argv[1], "ring") == 0) {
            if (argc >= 3) base = strtoul(argv[2], NULL, 16);
            if (argc >= 4 && strcmp(argv[3], "loop") == 0) lb = 1;
            if (mt5867_emac_ring_init(base, mac, lb) != 0) {
                kprintf("emac ring init failed\n");
                return -1;
            }
            kprintf("EMAC0 ring up mem=0x%08x lb=%d\n", base, lb);
        } else {
            if (argc >= 3 && parse_hex_byte_mac(argv[2], mac) != 0) {
                kprintf("bad mac\n");
                return -1;
            }
            if (argc >= 4 && strcmp(argv[3], "loop") == 0) lb = 1;
            mt5867_emac_init_regs(base, mac, lb);
            kprintf("EMAC0 init rbqp=0x%08x lb=%d\n", base, lb);
        }
    } else if (strcmp(argv[1], "tx") == 0 && argc >= 4) {
        uint32_t buf = strtoul(argv[2], NULL, 0);
        uint32_t len = strtoul(argv[3], NULL, 0);
        if (mt5867_emac_tx_submit(buf, len) != 0) {
            kprintf("bad tx len\n");
            return -1;
        }
        kprintf("EMAC0 tx buf=0x%08x len=%u\n", buf, len);
    } else if (strcmp(argv[1], "phy_w") == 0 && argc >= 5) {
        uint8_t phy = (uint8_t)strtoul(argv[2], NULL, 0);
        uint8_t reg = (uint8_t)strtoul(argv[3], NULL, 0);
        uint16_t val = (uint16_t)strtoul(argv[4], NULL, 0);
        if (mt5867_emac_phy_write(phy, reg, val) != 0) {
            kprintf("MDIO write timeout\n");
            return -1;
        }
        kprintf("PHY[%u][%u] <- 0x%04x\n", (uint32_t)phy, (uint32_t)reg, (uint32_t)val);
    } else {
        kprintf("usage: emac [dump|edump|autoneg|ebist|init|ring|tx|phy_w ...]\n");
        return -1;
    }
    return 0;
}

static int cmd_dhcp(int argc, const char *const argv[])
{
    uint32_t ip = 0U, srv = 0U;
    (void)argc; (void)argv;
    return net_dhcp(&ip, &srv);
}

static int cmd_ping(int argc, const char *const argv[])
{
    uint32_t ip = 0U;
    uint32_t cnt = 1U;
    const char *s = (argc >= 2) ? argv[1] : env_get("serverip");

    if (!s || net_parse_ip(s, &ip) != 0) {
        kprintf("usage: ping <ip> [count]\n");
        return -1;
    }
    if (argc >= 3) cnt = strtoul(argv[2], NULL, 0);
    return net_ping(ip, cnt);
}

static int cmd_tftpboot(int argc, const char *const argv[])
{
    uint32_t dst, srv = 0U, bytes = 0U;
    const char *file;
    const char *sip;
    char sz_buf[16];

    if (argc < 3) {
        kprintf("usage: tftpboot <addr> <file> [serverip]\n");
        return -1;
    }
    dst = strtoul(argv[1], NULL, 16);
    file = argv[2];
    sip = (argc >= 4) ? argv[3] : env_get("serverip");
    if (!sip || net_parse_ip(sip, &srv) != 0) {
        kprintf("bad serverip\n");
        return -1;
    }
    if (net_tftp_get(srv, file, dst, &bytes) != 0) {
        return -1;
    }
    ksnprintf(sz_buf, sizeof(sz_buf), "0x%x", bytes);
    (void)env_set("filesize", sz_buf);
    return 0;
}

static int cmd_fcie(int argc, const char *const argv[])
{
    if (argc < 2 || strcmp(argv[1], "dump") == 0) {
        kprintf("FCIE @ 0x%08x evt=0x%04x ctrl=0x%04x cfg=0x%04x mode=0x%04x sts=0x%04x\n",
                (uint32_t)MT5867_FCIE_BASE,
                (uint32_t)mt5867_fcie_read_reg(MT5867_FCIE_EVENT_OFF),
                (uint32_t)mt5867_fcie_read_reg(MT5867_FCIE_CTRL_OFF),
                (uint32_t)mt5867_fcie_read_reg(MT5867_FCIE_CFG_OFF),
                (uint32_t)mt5867_fcie_read_reg(MT5867_FCIE_MODE_OFF),
                (uint32_t)mt5867_fcie_read_reg(MT5867_FCIE_SD_STS_OFF));
    } else if (strcmp(argv[1], "init") == 0) {
        int rc = mmc_probe_fcie();
        if (rc != 0) {
            kprintf("FCIE card init failed (%d)\n", rc);
            return rc;
        }
        mt5867_fcie_print_card_info();
    } else if (strcmp(argv[1], "info") == 0) {
        mt5867_fcie_print_card_info();
    } else if (strcmp(argv[1], "extcsd") == 0) {
        uint8_t buf[512];
        uint32_t secs;
        if (mt5867_fcie_read_ext_csd(buf) != 0) {
            kprintf("FCIE EXT_CSD read failed\n");
            return -1;
        }
        secs = (uint32_t)buf[212] | ((uint32_t)buf[213] << 8) |
               ((uint32_t)buf[214] << 16) | ((uint32_t)buf[215] << 24);
        kprintf("EXT_CSD: rev=%u sec_cnt=%u bus_w=%u hs=%u part_cfg=0x%02x boot_kb=%u\n",
                (uint32_t)buf[192], secs, (uint32_t)buf[183],
                (uint32_t)buf[185], (uint32_t)buf[179], (uint32_t)buf[226] * 128U);
    } else if (strcmp(argv[1], "switch") == 0 && argc >= 4) {
        uint8_t idx = (uint8_t)strtoul(argv[2], NULL, 0);
        uint8_t val = (uint8_t)strtoul(argv[3], NULL, 0);
        if (mt5867_fcie_switch(idx, val) != 0) {
            kprintf("FCIE CMD6 switch failed\n");
            return -1;
        }
        kprintf("FCIE CMD6[%u]=0x%02x ok\n", (uint32_t)idx, (uint32_t)val);
    } else if (strcmp(argv[1], "cifd") == 0 && argc >= 5) {
        uint32_t addr = strtoul(argv[3], NULL, 16);
        uint32_t bytes = strtoul(argv[4], NULL, 0);
        if (strcmp(argv[2], "r") == 0) {
            if (mt5867_fcie_cifd_read((uint8_t *)(uintptr_t)addr, bytes) != 0) return -1;
            kprintf("FCIE CIFD read %u B -> 0x%08x\n", bytes, addr);
        } else if (strcmp(argv[2], "w") == 0) {
            if (mt5867_fcie_cifd_write((const uint8_t *)(uintptr_t)addr, bytes) != 0) return -1;
            kprintf("FCIE CIFD write %u B <- 0x%08x\n", bytes, addr);
        } else {
            return -1;
        }
    } else if (strcmp(argv[1], "reset") == 0) {
        (void)mt5867_fcie_reset();
        kprintf("FCIE reset ok\n");
    } else if (strcmp(argv[1], "pads") == 0) {
        mt5867_fcie_pads_switch_bypass();
        kprintf("FCIE pads bypass ok\n");
    } else if (strcmp(argv[1], "clk") == 0 && argc >= 3) {
        uint8_t p = (uint8_t)strtoul(argv[2], NULL, 0);
        mt5867_fcie_clock_setting(p);
        kprintf("FCIE clk=0x%02x ok\n", (uint32_t)p);
    } else if (strcmp(argv[1], "mask") == 0) {
        mt5867_fcie_mask_ctrl_bits();
        kprintf("FCIE ctrl=0x%04x\n", (uint32_t)mt5867_fcie_read_reg(MT5867_FCIE_CTRL_OFF));
    } else if (strcmp(argv[1], "en") == 0) {
        mt5867_fcie_set_mode_bits(1);
        kprintf("FCIE enabled\n");
    } else if (strcmp(argv[1], "dis") == 0) {
        mt5867_fcie_set_mode_bits(0);
        kprintf("FCIE disabled\n");
    } else {
        kprintf("usage: fcie [dump|init|info|extcsd|switch|cifd|reset|mask|en|dis]\n");
        return -1;
    }
    return 0;
}

static int cmd_mmc(int argc, const char *const argv[])
{
    if (argc < 2 || strcmp(argv[1], "info") == 0) {
        const mmc_dev_t *d = mmc_get_dev();
        kprintf("dev=%s init=%d blocks=%u\n", d->name, d->initialized, d->total_blocks);
    } else if (strcmp(argv[1], "init") == 0) {
        int rc = mmc_probe_fcie();
        if (rc != 0) {
            kprintf("mmc init failed (%d)\n", rc);
            return rc;
        }
        mt5867_fcie_print_card_info();
    } else if (strcmp(argv[1], "part") == 0) {
        mmc_print_parts();
    } else if (strcmp(argv[1], "rescan") == 0) {
        int n = mmc_scan_parts();
        kprintf("mmc rescan: %d live part(s) (table=%s)\n", n, mmc_part_table_type());
    } else if (strcmp(argv[1], "ramdisk") == 0 && argc >= 4) {
        uint32_t base = strtoul(argv[2], NULL, 0);
        uint32_t sz = strtoul(argv[3], NULL, 0);
        if (mmc_attach_ramdisk(base, sz) != 0) {
            kprintf("ramdisk attach failed\n");
            return -1;
        }
        kprintf("ramdisk0 @ 0x%08x (%u blocks)\n", base, sz >> 9);
    } else if (strcmp(argv[1], "read") == 0 && argc >= 5) {
        uint32_t addr = strtoul(argv[2], NULL, 0);
        uint32_t lba = strtoul(argv[3], NULL, 0);
        uint32_t cnt = strtoul(argv[4], NULL, 0);
        if (mmc_read(lba, cnt, (void *)(uintptr_t)addr) != 0) {
            kprintf("mmc read failed\n");
            return -1;
        }
        kprintf("mmc read %u blk(s) lba=%u -> 0x%08x\n", cnt, lba, addr);
    } else if (strcmp(argv[1], "write") == 0 && argc >= 5) {
        uint32_t addr = strtoul(argv[2], NULL, 0);
        uint32_t lba = strtoul(argv[3], NULL, 0);
        uint32_t cnt = strtoul(argv[4], NULL, 0);
        if (mmc_write(lba, cnt, (const void *)(uintptr_t)addr) != 0) {
            kprintf("mmc write failed\n");
            return -1;
        }
        kprintf("mmc write %u blk(s) 0x%08x -> lba=%u\n", cnt, addr, lba);
    } else if (strcmp(argv[1], "read.p") == 0 && argc >= 5) {
        uint32_t addr = strtoul(argv[2], NULL, 16);
        const char *part = argv[3];
        uint32_t len = strtoul(argv[4], NULL, 16);
        if (mmc_read_part(part, 0U, len, (void *)(uintptr_t)addr) != 0) {
            kprintf("mmc read.p %s failed\n", part);
            return -1;
        }
        kprintf("mmc read.p %s 0x%x -> 0x%08x\n", part, len, addr);
    } else if (strcmp(argv[1], "write.p") == 0 && argc >= 5) {
        uint32_t addr = strtoul(argv[2], NULL, 16);
        const char *part = argv[3];
        uint32_t len = strtoul(argv[4], NULL, 16);
        if (mmc_write_part(part, 0U, len, (const void *)(uintptr_t)addr) != 0) {
            kprintf("mmc write.p %s failed\n", part);
            return -1;
        }
        kprintf("mmc write.p %s 0x%x <- 0x%08x\n", part, len, addr);
    } else if (strcmp(argv[1], "read.p.continue") == 0 && argc >= 6) {
        uint32_t addr = strtoul(argv[2], NULL, 16);
        const char *part = argv[3];
        uint32_t blk_off = strtoul(argv[4], NULL, 16);
        uint32_t len = strtoul(argv[5], NULL, 16);
        if (mmc_read_part_continue(part, blk_off, len, (void *)(uintptr_t)addr) != 0) {
            kprintf("mmc read.p.continue %s failed\n", part);
            return -1;
        }
        kprintf("mmc read.p.continue %s +0x%x 0x%x -> 0x%08x\n", part, blk_off, len, addr);
    } else if (strcmp(argv[1], "write.p.continue") == 0 && argc >= 6) {
        uint32_t addr = strtoul(argv[2], NULL, 16);
        const char *part = argv[3];
        uint32_t blk_off = strtoul(argv[4], NULL, 16);
        uint32_t len = strtoul(argv[5], NULL, 16);
        if (mmc_write_part_continue(part, blk_off, len, (const void *)(uintptr_t)addr) != 0) {
            kprintf("mmc write.p.continue %s failed\n", part);
            return -1;
        }
        kprintf("mmc write.p.continue %s +0x%x 0x%x <- 0x%08x\n", part, blk_off, len, addr);
    } else if (strcmp(argv[1], "erase.p") == 0 && argc >= 3) {
        uint32_t blks = (argc >= 4) ? strtoul(argv[3], NULL, 0) : 16U;
        if (mmc_erase_part(argv[2], blks) != 0) {
            kprintf("mmc erase.p %s failed\n", argv[2]);
            return -1;
        }
        kprintf("mmc erase.p %s (%u blks) ok\n", argv[2], blks);
    } else {
        kprintf("usage: mmc [info|init|part|ramdisk|read|write|read.p|write.p|erase.p ...]\n");
        return -1;
    }
    return 0;
}

static int cmd_gpt(int argc, const char *const argv[])
{
    if (argc < 2 || strcmp(argv[1], "info") == 0) {
        return gpt_inspect();
    } else if (strcmp(argv[1], "write") == 0) {
        if (gpt_write_default() != 0) {
            kprintf("gpt write failed\n");
            return -1;
        }
        return 0;
    } else if (strcmp(argv[1], "find") == 0 && argc >= 3) {
        uint32_t start = 0U, num = 0U;
        if (gpt_find_part(argv[2], &start, &num) != 0) {
            kprintf("gpt part not found: %s\n", argv[2]);
            return -1;
        }
        kprintf("GPT[%s]: start=%u blks=%u\n", argv[2], start, num);
        return 0;
    }
    kprintf("usage: gpt [write|info|find <name>]\n");
    return -1;
}

static int cmd_sparse(int argc, const char *const argv[])
{
    uint32_t out_b = 0U;

    if (argc < 3) {
        kprintf("usage: sparse info <addr>|ram <src> <dst> <max>|mmc <src> <lba> <max_lbas>\n");
        return -1;
    }
    if (strcmp(argv[1], "info") == 0) {
        return sparse_inspect(strtoul(argv[2], NULL, 16));
    } else if (strcmp(argv[1], "ram") == 0 && argc >= 5) {
        uint32_t src = strtoul(argv[2], NULL, 16);
        uint32_t dst = strtoul(argv[3], NULL, 16);
        uint32_t max_b = strtoul(argv[4], NULL, 16);
        if (sparse_unpack_ram(src, dst, max_b, &out_b) != 0) {
            kprintf("sparse ram unpack failed\n");
            return -1;
        }
        kprintf("sparse ram ok: 0x%08x (%u bytes)\n", dst, out_b);
        return 0;
    } else if (strcmp(argv[1], "mmc") == 0 && argc >= 5) {
        uint32_t src = strtoul(argv[2], NULL, 16);
        uint32_t lba = strtoul(argv[3], NULL, 0);
        uint32_t max_l = strtoul(argv[4], NULL, 0);
        if (sparse_write_mmc(src, lba, max_l, &out_b) != 0) {
            kprintf("sparse mmc write failed\n");
            return -1;
        }
        kprintf("sparse mmc ok: lba=%u (%u bytes)\n", lba, out_b);
        return 0;
    }
    return -1;
}

static int cmd_bcb(int argc, const char *const argv[])
{
    uint32_t lba;

    if (argc < 3) {
        kprintf("usage: bcb read <lba>|set <lba> <cmd> [recovery]|clr <lba>\n");
        return -1;
    }
    lba = strtoul(argv[2], NULL, 0);
    if (strcmp(argv[1], "read") == 0) {
        return bcb_dump(lba);
    } else if (strcmp(argv[1], "set") == 0 && argc >= 4) {
        const char *rec = (argc >= 5) ? argv[4] : NULL;
        if (bcb_set(lba, argv[3], rec) != 0) {
            kprintf("bcb set failed\n");
            return -1;
        }
        kprintf("BCB written @ lba=%u cmd=%s\n", lba, argv[3]);
        return 0;
    } else if (strcmp(argv[1], "clr") == 0) {
        if (bcb_clear(lba) != 0) return -1;
        kprintf("BCB cleared @ lba=%u\n", lba);
        return 0;
    }
    return -1;
}

static int cmd_osd(int argc, const char *const argv[])
{
    if (argc < 2) {
        kprintf("usage: osd create [fb] <w> <h>|pixel <x> <y> <argb>|rect <x> <y> <w> <h> <argb>|progress <pct>\n");
        return -1;
    }
    if (strcmp(argv[1], "create") == 0 && argc >= 4) {
        uint32_t fb = (argc >= 5) ? strtoul(argv[2], NULL, 16) : (uint32_t)MT5867_BOOTLOGO_BUF_PHYS;
        uint32_t w = strtoul(argv[(argc >= 5) ? 3 : 2], NULL, 0);
        uint32_t h = strtoul(argv[(argc >= 5) ? 4 : 3], NULL, 0);
        return mt5867_osd_create(fb, w, h);
    } else if (strcmp(argv[1], "pixel") == 0 && argc >= 5) {
        return mt5867_osd_draw_pixel(strtoul(argv[2], NULL, 0),
                                     strtoul(argv[3], NULL, 0),
                                     strtoul(argv[4], NULL, 16));
    } else if (strcmp(argv[1], "rect") == 0 && argc >= 7) {
        return mt5867_osd_draw_rect(strtoul(argv[2], NULL, 0),
                                    strtoul(argv[3], NULL, 0),
                                    strtoul(argv[4], NULL, 0),
                                    strtoul(argv[5], NULL, 0),
                                    strtoul(argv[6], NULL, 16));
    } else if (strcmp(argv[1], "progress") == 0 && argc >= 3) {
        return mt5867_osd_draw_progress(strtoul(argv[2], NULL, 0));
    }
    return -1;
}

static int cmd_logo(int argc, const char *const argv[])
{
    uint32_t addr, max_l = 0U;
    if (argc < 2) {
        kprintf("usage: logo <addr> [max_len]\n");
        return -1;
    }
    addr = strtoul(argv[1], NULL, 16);
    if (argc >= 3) max_l = strtoul(argv[2], NULL, 0);
    return mt5867_jpeg_inspect(addr, max_l);
}

static int cmd_ext4mount(int argc, const char *const argv[])
{
    uint32_t lba = (argc >= 2) ? strtoul(argv[1], NULL, 0) : 0U;
    return ext4_mount(lba);
}

static int cmd_ext4ls(int argc, const char *const argv[])
{
    return ext4_ls((argc >= 2) ? argv[1] : "/");
}

static int cmd_ext4size(int argc, const char *const argv[])
{
    uint32_t sz = 0U;
    char sz_buf[16];
    if (argc < 2) return -1;
    if (ext4_filesize(argv[1], &sz) != 0) {
        kprintf("ext4size: not found: %s\n", argv[1]);
        return -1;
    }
    ksnprintf(sz_buf, sizeof(sz_buf), "0x%x", sz);
    (void)env_set("filesize", sz_buf);
    kprintf("ext4size %s = %u bytes\n", argv[1], sz);
    return 0;
}

static int cmd_ext4load(int argc, const char *const argv[])
{
    uint32_t dst, max_b = 0U, got = 0U;
    char sz_buf[16];

    if (argc < 3) {
        kprintf("usage: ext4load <addr> <path> [max_bytes]\n");
        return -1;
    }
    dst = strtoul(argv[1], NULL, 16);
    if (argc >= 4) max_b = strtoul(argv[3], NULL, 0);
    if (ext4_load(argv[2], dst, max_b, &got) != 0) {
        return -1;
    }
    ksnprintf(sz_buf, sizeof(sz_buf), "0x%x", got);
    (void)env_set("filesize", sz_buf);
    return 0;
}

static int cmd_ac(int argc, const char *const argv[])
{
    if (argc < 2) {
        kprintf("usage: ac <key> [val]\n");
        return -1;
    }
    if (env_bootargs_add(argv[1], (argc >= 3) ? argv[2] : NULL) != 0) {
        return -1;
    }
    kprintf("bootargs=%s\n", env_get("bootargs"));
    return 0;
}

static int cmd_dc(int argc, const char *const argv[])
{
    if (argc < 2) {
        kprintf("usage: dc <key>\n");
        return -1;
    }
    if (env_bootargs_del(argv[1]) != 0) {
        return -1;
    }
    kprintf("bootargs=%s\n", env_get("bootargs"));
    return 0;
}

static int cmd_lz4(int argc, const char *const argv[])
{
    uint32_t src, slen, dst, dcap;
    int out_len;

    if (argc < 6 || strcmp(argv[1], "-d") != 0) {
        kprintf("usage: lz4 -d <src> <slen> <dst> <dlen>\n");
        return -1;
    }
    src = strtoul(argv[2], NULL, 16);
    slen = strtoul(argv[3], NULL, 16);
    dst = strtoul(argv[4], NULL, 16);
    dcap = strtoul(argv[5], NULL, 16);
    out_len = lz4_decompress_auto((const uint8_t *)(uintptr_t)src, slen,
                                  (uint8_t *)(uintptr_t)dst, dcap);
    if (out_len < 0) {
        kprintf("lz4 decompress failed\n");
        return -1;
    }
    kprintf("lz4 ok: %u -> %d bytes\n", slen, out_len);
    return 0;
}

static int cmd_loadx(int argc, const char *const argv[])
{
    uint32_t dst, max_b = 0x00400000U, got = 0U;
    char sz_buf[16];

    if (argc < 2) {
        kprintf("usage: loadx <addr> [max_bytes]\n");
        return -1;
    }
    dst = strtoul(argv[1], NULL, 16);
    if (argc >= 3) max_b = strtoul(argv[2], NULL, 16);
    if (xmodem_recv(dst, max_b, &got) != 0) {
        kprintf("loadx failed\n");
        return -1;
    }
    ksnprintf(sz_buf, sizeof(sz_buf), "0x%x", got);
    (void)env_set("filesize", sz_buf);
    kprintf("loadx ok: 0x%08x (%u bytes)\n", dst, got);
    return 0;
}

static int cmd_md(int argc, const char *const argv[])
{
    uint32_t addr, cnt = 4U, i;
    if (argc < 2) return -1;
    addr = strtoul(argv[1], NULL, 16);
    if (argc >= 3) cnt = strtoul(argv[2], NULL, 0);
    if (cnt > 64U) cnt = 64U;
    for (i = 0U; i < cnt; ++i) {
        kprintf("0x%08x: 0x%08x\n", addr + i * 4U, mmio_read32(addr + i * 4U));
    }
    return 0;
}

static int cmd_mw(int argc, const char *const argv[])
{
    uint32_t addr, val;
    if (argc < 3) return -1;
    addr = strtoul(argv[1], NULL, 16);
    val = strtoul(argv[2], NULL, 16);
    mmio_write32(addr, val);
    return 0;
}

static int cmd_cp(int argc, const char *const argv[])
{
    uint32_t src, dst, len;
    if (argc < 4) return -1;
    src = strtoul(argv[1], NULL, 16);
    dst = strtoul(argv[2], NULL, 16);
    len = strtoul(argv[3], NULL, 0);
    memcpy((void *)(uintptr_t)dst, (const void *)(uintptr_t)src, len);
    kprintf("copied %u bytes\n", len);
    return 0;
}

static int cmd_cmp(int argc, const char *const argv[])
{
    uint32_t a, b, len;
    if (argc < 4) return -1;
    a = strtoul(argv[1], NULL, 16);
    b = strtoul(argv[2], NULL, 16);
    len = strtoul(argv[3], NULL, 0);
    if (memcmp((const void *)(uintptr_t)a, (const void *)(uintptr_t)b, len) == 0) {
        kprintf("equal (%u bytes)\n", len);
        return 0;
    }
    kprintf("mismatch\n");
    return -1;
}

static int cmd_mtest(int argc, const char *const argv[])
{
    uint32_t start, len, i;
    volatile uint32_t *p;

    if (argc < 3) {
        kprintf("usage: mtest <addr> <words>\n");
        return -1;
    }
    start = strtoul(argv[1], NULL, 16);
    len = strtoul(argv[2], NULL, 0);
    p = (volatile uint32_t *)(uintptr_t)start;

    for (i = 0U; i < len; ++i) {
        p[i] = 0xA55A0000U ^ i;
    }
    for (i = 0U; i < len; ++i) {
        if (p[i] != (0xA55A0000U ^ i)) {
            kprintf("mtest fail @ 0x%08x\n", start + i * 4U);
            return -1;
        }
    }
    kprintf("mtest ok (%u words @ 0x%08x)\n", len, start);
    return 0;
}

static int cmd_crc32(int argc, const char *const argv[])
{
    uint32_t addr, len, crc;
    if (argc < 3) return -1;
    addr = strtoul(argv[1], NULL, 16);
    len = strtoul(argv[2], NULL, 0);
    crc = crc32_calc(0U, (const void *)(uintptr_t)addr, len);
    kprintf("crc32(0x%08x, %u)=0x%08x\n", addr, len, crc);
    return 0;
}

static int cmd_printenv(int argc, const char *const argv[])
{
    if (argc >= 2) {
        const char *v = env_get(argv[1]);
        if (!v) {
            kprintf("not set: %s\n", argv[1]);
            return -1;
        }
        kprintf("%s=%s\n", argv[1], v);
        return 0;
    }
    env_print_all();
    return 0;
}

static int cmd_setenv(int argc, const char *const argv[])
{
    char val[CONFIG_SYS_CBSIZE];
    int i;
    size_t pos = 0U;

    if (argc < 2) return -1;
    if (argc == 2) {
        return env_del(argv[1]);
    }
    for (i = 2; i < argc; ++i) {
        size_t len = strlen(argv[i]);
        if (i > 2 && pos + 1U < sizeof(val)) {
            val[pos++] = ' ';
        }
        if (pos + len >= sizeof(val)) {
            break;
        }
        memcpy(&val[pos], argv[i], len);
        pos += len;
    }
    val[pos] = '\0';
    return env_set(argv[1], val);
}

static int cmd_saveenv(int argc, const char *const argv[])
{
    uint32_t dst;
    if (argc >= 2 && strcmp(argv[1], "mmc") == 0) {
        if (env_save_emmc() != 0) {
            kprintf("saveenv mmc failed\n");
            return -1;
        }
        return 0;
    }
    if (argc < 2 && mmc_get_dev()->initialized && env_save_emmc() == 0) {
        return 0;
    }
    dst = (argc >= 2) ? strtoul(argv[1], NULL, 16) : env_storage_addr();
    env_save(dst);
    kprintf("env saved @ 0x%08x crc=0x%08x\n", dst, env_crc32());
    return 0;
}

static int cmd_loadenv(int argc, const char *const argv[])
{
    uint32_t src;
    if (argc < 2) return -1;
    if (strcmp(argv[1], "mmc") == 0) {
        if (env_load_emmc() != 0) {
            kprintf("loadenv mmc failed\n");
            return -1;
        }
        return 0;
    }
    src = strtoul(argv[1], NULL, 16);
    if (env_load(src) != 0) {
        kprintf("bad env crc @ 0x%08x\n", src);
        return -1;
    }
    kprintf("env loaded @ 0x%08x crc=0x%08x\n", src, env_crc32());
    return 0;
}

static int cmd_run(int argc, const char *const argv[])
{
    const char *val;
    if (argc < 2) return -1;
    val = env_get(argv[1]);
    if (!val) {
        kprintf("var not found: %s\n", argv[1]);
        return -1;
    }
    return shell_run_line(val);
}

static int cmd_source(int argc, const char *const argv[])
{
    const char *p;
    uint32_t addr, max_len = 8192U, off = 0U, executed = 0U;
    char line[CONFIG_SYS_CBSIZE];

    if (argc < 2) {
        kprintf("usage: source <addr> [max_len]\n");
        return -1;
    }
    addr = strtoul(argv[1], NULL, 16);
    if (argc >= 3) max_len = strtoul(argv[2], NULL, 0);
    p = (const char *)(uintptr_t)addr;

    while (off < max_len && p[off] != '\0' && !g_should_quit) {
        size_t len = 0U;
        while (off < max_len && p[off] != '\0' && p[off] != '\n' && p[off] != '\r') {
            if (len + 1U < sizeof(line)) {
                line[len++] = p[off];
            }
            off++;
        }
        while (off < max_len && (p[off] == '\n' || p[off] == '\r')) {
            off++;
        }
        line[len] = '\0';
        if (line[0] == '%') {
            break;
        }
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }
        (void)shell_run_line(line);
        executed++;
    }
    kprintf("source @ 0x%08x: %u line(s) run\n", addr, executed);
    return 0;
}

static int cmd_bootinfo(int argc, const char *const argv[])
{
    uint32_t addr = (argc >= 2) ? strtoul(argv[1], NULL, 16) : (uint32_t)MT5867_KERNEL_LOAD_ADDR;
    return android_boot_inspect(addr);
}

static int cmd_mbootinfo(int argc, const char *const argv[])
{
    uint32_t addr;
    if (argc < 2) {
        kprintf("usage: mbootinfo <addr>\n");
        return -1;
    }
    addr = strtoul(argv[1], NULL, 16);
    return mboot_hdr_inspect(addr);
}

static int cmd_bootm(int argc, const char *const argv[])
{
    uint32_t addr = (argc >= 2) ? strtoul(argv[1], NULL, 16) : (uint32_t)MT5867_KERNEL_LOAD_ADDR;
    int dry = (argc >= 3 && strcmp(argv[2], "-n") == 0) ? 1 : 0;
    return android_boot_execute(addr, dry);
}

static int cmd_bootcheck(int argc, const char *const argv[])
{
    const char *part = NULL;
    int dry = 0;
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-n") == 0) {
            dry = 1;
        } else {
            part = argv[i];
        }
    }
    return mt5867_bootcheck(part, dry);
}

static int cmd_rtpm(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    return mt5867_rtpm_load_and_start();
}

static int cmd_go(int argc, const char *const argv[])
{
    uint32_t addr, rc;
    if (argc < 2) return -1;
    addr = strtoul(argv[1], NULL, 16);
    rc = boot_go(addr);
    kprintf("go 0x%08x -> 0x%08x\n", addr, rc);
    return 0;
}

static int cmd_fdt(int argc, const char *const argv[])
{
    if (argc < 2) {
        kprintf("usage: fdt <addr>|info <addr>|ls <addr>|patch <addr> [cap] [ird_s] [ird_e]\n");
        return -1;
    }
    if (strcmp(argv[1], "info") == 0 && argc >= 3) {
        return fdt_inspect(strtoul(argv[2], NULL, 16));
    } else if (strcmp(argv[1], "ls") == 0 && argc >= 3) {
        return fdt_ls(strtoul(argv[2], NULL, 16));
    } else if (strcmp(argv[1], "patch") == 0 && argc >= 3) {
        uint32_t addr = strtoul(argv[2], NULL, 16);
        uint32_t cap = (argc >= 4) ? strtoul(argv[3], NULL, 16) : 0x10000U;
        uint32_t ird_s = (argc >= 5) ? strtoul(argv[4], NULL, 16) : 0U;
        uint32_t ird_e = (argc >= 6) ? strtoul(argv[5], NULL, 16) : 0U;
        return fdt_patch_chosen(addr, cap, env_get("bootargs"), ird_s, ird_e);
    } else if (strcmp(argv[1], "mem") == 0 && argc >= 3) {
        uint32_t addr = strtoul(argv[2], NULL, 16);
        uint32_t cap = (argc >= 4) ? strtoul(argv[3], NULL, 16) : 0x10000U;
        uint32_t base = (argc >= 5) ? strtoul(argv[4], NULL, 16) : (uint32_t)MT5867_KERNEL_POOL1_PHYS;
        uint32_t size = (argc >= 6) ? strtoul(argv[5], NULL, 16) : (uint32_t)MT5867_KERNEL_POOL1_SIZE;
        return fdt_add_memory_node(addr, cap, base, size);
    }
    return fdt_inspect(strtoul(argv[1], NULL, 16));
}

static int cmd_bootflag(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    g_gd.wakeup_flag = mmio_read32(MT5867_WAKEUP_FLAG_REG);
    kprintf("0x%08x=0x%08x%s\n", (uint32_t)MT5867_WAKEUP_FLAG_REG, g_gd.wakeup_flag,
            (g_gd.wakeup_flag == MT5867_WAKEUP_FLAG_MAGIC) ? " (STR)" : "");
    return 0;
}

static int cmd_uartoff(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    mt5867_serial_disable_pad();
    return 0;
}

static int cmd_optee(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    kprintf("OP-TEE stub (signed handoff required on retail hardware)\n");
    return 0;
}

static int cmd_quit(int argc, const char *const argv[])
{
    (void)argc; (void)argv;
    g_should_quit = 1;
    kprintf("bye\n");
    return 0;
}

static const shell_cmd_t g_cmds[] = {
    { "help",      cmd_help,      "List commands" },
    { "version",   cmd_version,   "Show version" },
    { "bdinfo",    cmd_bdinfo,    "Board info" },
    { "memmap",    cmd_memmap,    "MIU0 MMAP_MI memory map" },
    { "get_mmap",  cmd_get_mmap,  "Lookup MMAP_MI region" },
    { "m2e",       cmd_m2e,       "Export MMAP_MI region to env" },
    { "miu",       cmd_miu,       "MIU0 regs or 'flush'" },
    { "clk",       cmd_clk,       "ChipID / CLKGEN / CHIPTOP dump" },
    { "chipid",    cmd_clk,       "Alias for clk" },
    { "pm",        cmd_pm,        "PM / STR / wakeup status or 'pm51'" },
    { "checkstr",  cmd_checkstr,  "Validate STR resume header" },
    { "dcache",    cmd_dcache,    "D-cache + MIU pipe clean|inv <addr> <len>" },
    { "cpuinfo",   cmd_cpuinfo,   "CP15 CPU registers" },
    { "psci",      cmd_psci,      "PSCI SMC call [fid] [a1..a3]" },
    { "heap",      cmd_heap,      "Heap stats or 'test'" },
    { "timer",     cmd_timer,     "PIU Timer1 read or 'rst'" },
    { "udelay",    cmd_udelay,    "Microsecond delay" },
    { "sleep",     cmd_sleep,     "Millisecond delay" },
    { "wdt",       cmd_wdt,       "Watchdog control" },
    { "reset",     cmd_reset,     "Software chip reset" },
    { "riu",       cmd_riu,       "RIU r8/r16/w8/w16/bit" },
    { "gpio",      cmd_gpio,      "GPIO inp/get/out" },
    { "i2c",       cmd_i2c,       "SW-I2C cfg/probe/read/write" },
    { "sar",       cmd_sar,       "SAR ADC read" },
    { "ir",        cmd_ir,        "IR controller status" },
    { "pwm",       cmd_pwm,       "PWM status or set <ch> <per> <duty>" },
    { "emac",      cmd_emac,      "EMAC0 dump/edump/autoneg/ebist/init/ring/tx/phy_w" },
    { "dhcp",      cmd_dhcp,      "DHCP lease acquisition" },
    { "ping",      cmd_ping,      "ICMP ping <ip>" },
    { "tftpboot",  cmd_tftpboot,  "TFTP download <addr> <file>" },
    { "fcie",      cmd_fcie,      "FCIE dump/init/info/extcsd/switch/cifd/reset" },
    { "mmc",       cmd_mmc,       "MMC info/init/part/ramdisk/read/write/read.p/write.p/erase.p" },
    { "gpt",       cmd_gpt,       "EFI GPT write/info/find" },
    { "sparse",    cmd_sparse,    "Android sparse info/ram/mmc" },
    { "bcb",       cmd_bcb,       "Android BCB read/set/clr" },
    { "ext4mount", cmd_ext4mount, "Mount ext2/ext4 partition at <lba>" },
    { "ext4ls",    cmd_ext4ls,    "List ext2/ext4 directory" },
    { "ext4size",  cmd_ext4size,  "Query ext2/ext4 file size" },
    { "ext4load",  cmd_ext4load,  "Load ext2/ext4 file to RAM" },
    { "osd",       cmd_osd,       "OSD ARGB8888 create/pixel/rect/progress" },
    { "logo",      cmd_logo,      "Inspect JPEG/JFIF bootlogo" },
    { "lz4",       cmd_lz4,       "LZ4 decompress: lz4 -d <src> <slen> <dst> <dlen>" },
    { "loadx",     cmd_loadx,     "XMODEM-CRC receive over UART0" },
    { "md",        cmd_md,        "Memory dump" },
    { "mw",        cmd_mw,        "Memory write" },
    { "cp",        cmd_cp,        "Memory copy" },
    { "cmp",       cmd_cmp,       "Memory compare" },
    { "mtest",     cmd_mtest,     "RAM read/write test" },
    { "crc32",     cmd_crc32,     "CRC32 checksum" },
    { "printenv",  cmd_printenv,  "Print environment" },
    { "setenv",    cmd_setenv,    "Set/delete variable" },
    { "saveenv",   cmd_saveenv,   "Save environment to RAM addr" },
    { "loadenv",   cmd_loadenv,   "Load environment from RAM addr" },
    { "ac",        cmd_ac,        "Add/replace bootargs key [val]" },
    { "dc",        cmd_dc,        "Delete bootargs key" },
    { "run",       cmd_run,       "Run env command string" },
    { "source",    cmd_source,    "Run newline script from RAM <addr>" },
    { "bootinfo",  cmd_bootinfo,  "Inspect Android boot / uImage header" },
    { "mbootinfo", cmd_mbootinfo, "Inspect MBOOT chunk header" },
    { "bootcheck", cmd_bootcheck, "Full OS boot flow [part] [-n]" },
    { "boot",      cmd_bootcheck, "Alias for bootcheck" },
    { "rtpm",      cmd_rtpm,      "Load RTPM partition and start PM51" },
    { "bootm",     cmd_bootm,     "Unpack & boot Android/uImage (-n dry-run)" },
    { "go",        cmd_go,        "Jump to ARM32 payload" },
    { "fdt",       cmd_fdt,       "Inspect/list/patch DT_TABLE or FDT" },
    { "bootflag",  cmd_bootflag,  "Read wakeup flag" },
    { "uartoff",   cmd_uartoff,   "Disable UART pad mux" },
    { "optee",     cmd_optee,     "OP-TEE stub status" },
    { "quit",      cmd_quit,      "Halt loop" },
};

static int cmd_help(int argc, const char *const argv[])
{
    size_t i;
    (void)argc; (void)argv;
    for (i = 0U; i < sizeof(g_cmds) / sizeof(g_cmds[0]); ++i) {
        kprintf("  %-10s %s\n", g_cmds[i].name, g_cmds[i].usage);
    }
    return 0;
}

static int exec_single(char *seg)
{
    const char *argv[CONFIG_CMD_MAXARGS];
    int argc = split_args(seg, argv, CONFIG_CMD_MAXARGS);
    size_t i;

    if (argc == 0) {
        return 0;
    }
    for (i = 0U; i < sizeof(g_cmds) / sizeof(g_cmds[0]); ++i) {
        if (strcmp(argv[0], g_cmds[i].name) == 0) {
            return g_cmds[i].handler(argc, argv);
        }
    }
    kprintf("unknown: %s\n", argv[0]);
    return -1;
}

int shell_run_line(const char *line)
{
    char raw[CONFIG_SYS_CBSIZE];
    char exp[CONFIG_SYS_CBSIZE];
    char *p = raw;
    int rc = 0;

    strncpy(raw, line, sizeof(raw) - 1U);
    raw[sizeof(raw) - 1U] = '\0';

    while (*p != '\0') {
        char *semi = strchr(p, ';');
        if (semi) {
            *semi = '\0';
        }
        expand_vars(p, exp, sizeof(exp));
        rc = exec_single(exp);
        if (!semi || g_should_quit) {
            break;
        }
        p = semi + 1;
    }
    return rc;
}

static int autoboot_countdown(void)
{
    const char *bd = env_get("bootdelay");
    int delay = bd ? (int)strtoul(bd, NULL, 10) : CONFIG_BOOTDELAY_DEFAULT;
    int i;

    if (delay <= 0) {
        return 0;
    }
    while (delay > 0) {
        kprintf("Hit any key to stop autoboot: %2d \r", delay);
        for (i = 0; i < 100; ++i) {
            if (mt5867_serial_tstc()) {
                (void)mt5867_serial_getc();
                kprintf("\n");
                return 0;
            }
            mt5867_mdelay(10U);
        }
        delay--;
    }
    kprintf("\n");
    return 1;
}

void shell_main_loop(void)
{
    char line[CONFIG_SYS_CBSIZE];

    g_should_quit = 0;
    if (autoboot_countdown()) {
        const char *bcmd = env_get("bootcmd");
        if (bcmd) {
            (void)shell_run_line(bcmd);
        }
    }

    while (!g_should_quit) {
        mt5867_serial_puts("MT5867>> ");
        (void)mt5867_serial_readline(line, sizeof(line));
        (void)shell_run_line(line);
    }

    for (;;) {
        __asm__ volatile ("wfi");
    }
}
