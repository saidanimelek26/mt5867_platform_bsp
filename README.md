# mt5867_platform_bsp

This is an unofficial project, not a leak. It is the result of personal effort to understand how MBOOT functions and how an entire platform can be built. The project is still under development and may not work as expected.

Bare-metal ARM32 bootloader/BSP (`v6.0`) for MediaTek MT9221 / MT5867 (`MT5867-H1V1-B2-S`, reference firmware `V8-T221T01-LF1V108`).

Warning: this codebase does not implement vendor `SECURITY_BOOT` / `OP-TEE` / `AVB` signing and must not be flashed to `MBOOT` on locked retail hardware. Test via `tools/sim_uart.py` or RAM-load (`tftpboot`/`loadx` + `go`) on unlocked development hardware.

## Layout
- `arch/arm/start.S` - ARM32 exception vectors with register-dump stubs, `VBAR` setup, SVC/IRQ stack setup, CP15 init with pre-disable D-cache flush, `v7_flush_dcache_all` (L1+L2 `CLIDR`/`CCSIDR`/`DCCISW`), `cpu_disable_caches_mmu`, range cache ops (`DCCIMVAC`/`DCIMVAC`), L1 MMU enable, PSCI `smc #0`, `__aeabi_uidivmod`, and CP15 fault/ID readers.
- `board/mt5867/mt5867.lds` - Linker script at `0x27400000` (36 MiB window, 16 KiB aligned `.bss`, 1 MiB heap).
- `board/mt5867/mt5867_except.c` - ARM32 exception frame and `DFSR`/`DFAR` UART0 dumper.
- `board/mt5867/mt5867_gic.c` - GICv2 distributor and CPU interface init (`0x16001000`, `0x16002000`).
- `board/mt5867/mt5867_timer.c` - PIU 12 MHz Timer0/Timer1, `udelay`/`mdelay`, watchdog (`0x3000..0x300A`), software reset (`0x2E5C = 0x79`).
- `board/mt5867/mt5867_mmu.c` - ARMv7 L1 1 MiB section page-table builder and `.rel.dyn` relocation helper.
- `board/mt5867/mt5867_board.c` - 7-stage `init_sequence`, `g_gd`, heap/env/mmc init, shell loop.
- `drivers/mt5867_uart.c` - 16550 UART0 (`0x1F201300`, reg-shift 3), `kprintf`, readline, TX drain (`mt5867_serial_flush`), UART pad disable (`0x1C24`).
- `drivers/mt5867_clk.c` - MIU pipe flush (`0x1F203100`), PA-to-MIU0 DMA bus translation (`0x20000000 -> 0x0`), DMA cache sync, `mt5867_cleanup_before_linux`, PM_TOP ChipID/ver/rev (`RIU 0x1E00/0x1E02`), CLKGEN/CHIPTOP inspection, EMAC EPHY RIU init.
- `drivers/mt5867_pm.c` - Suspend-To-RAM (`0x1F001D48`, `"MSTR"` validation), wakeup source (`0x1F206700`/`0x1F206704`), PM51 control (`0x1F203ADC`) and runtime PM51 MCU startup (`0x2E53`/`0x2E54`/`0x2B80`).
- `drivers/mt5867_miu.c` - MIU0 register dump and runtime `MMAP_MI` table lookup/env export (`get_mmap`, `m2e`).
- `drivers/mt5867_gpio.c` - 140-pin GPIO driver backed by `include/mt5867_gpio_table.h`.
- `drivers/mt5867_i2c.c` - GPIO bit-banged I2C master.
- `drivers/mt5867_sar.c` - 8-channel SAR ADC (`0x1F002800`, RIU `0x1480..0x148E`).
- `drivers/mt5867_ir_pwm.c` - IR controller (`0x1F007800`, 12 MHz) and PWM (`0x1F206600`) inspection and channel setup.
- `drivers/mt5867_emac.c` - EMAC0 (`0x1F204000`) split-16 regs, EPHY init, SA1..SA4 filters, Clause-22 MDIO, PHY auto-negotiation, loopback BIST (`ebist`), full MAC+PHY dump (`edump`), DMA-synced RX ring and TX submit.
- `drivers/mt5867_fcie.c` - FCIEv5 eMMC driver (`0x1F222600` + CIFD `0x1F222800` + EMMC_PLL `0x1F247E00` + CLKGEN `0x1F201790` + CHIPTOP `0x1F203D40/DB8`) with `+0xFC` hardware reset, SDR bypass pad/clock setup (300 kHz init -> 20 MHz transfer), D0-busy wait, CIFC readback verify, `CMD0/1/2/3/6/7/8/9/12/16/17/18/24`, MIU0 bus-translated chunked DMA, and retries.
- `drivers/mt5867_osd.c` - ARGB8888 OSD framebuffer canvas (`MI_BOOTLOGO_BUF` `0x426FD000`) and JPEG/JFIF header inspector.
- `lib/` - Freestanding word-aligned `libc`, `kvsnprintf`, IEEE CRC32, LZ4 block/frame decompressor, first-fit coalescing `kmalloc`/`kfree`.
- `common/` - 64 KiB CRC32 environment with `MPOOL` primary/backup eMMC persistence & `ac`/`dc` bootargs (`env.c`), live MStar (`0x1630`/`0x5840`) + EFI GPT partition auto-discovery (`mmc.c`, `gpt.c`), Android sparse unpacker (`sparse.c`), Android BCB (`bcb.c`), read-only ext2/ext4 (`ext4.c`), ARP/IPv4/ICMP/UDP/DHCP/TFTP (`net.c`), XMODEM-CRC (`xmodem.c`), Android boot v0-v2 / `uImage` / `DT_TABLE` / `FDT` (`/chosen` + `/memory@20200000` fixups + overlap-safe ramdisk relocation + legacy `ATAGs`) / MBOOT chunk parser (`image.c`), full OS boot orchestrator (`boot.c`), and shell & `source` script runner (`shell.c`).
- `tools/mt5867_board_sim.py` - Unicorn ARM32 virtual board (DRAM, BOOTLOGO buffer, GICv2, RIU, MIU flush, PM/STR/PM51, UART0, PIU, WDT, IR/PWM, GPIO+I2C EEPROM, SAR, FCIEv5 eMMC MIU-bus DMA+CIFD+EXT_CSD+reset, EMAC0+PHY+loopback+ARP/ICMP/DHCP/TFTP peer, XMODEM sender, PSCI SMC/SWI vectors).
- `tools/sim_uart.py` - Interactive UART0 console runner.
- `tools/run_tests.py` - End-to-end automated verification suite (standalone or with unpacked firmware dir).

## Build
```sh
make clean && make all
```
Requires `arm-none-eabi-gcc` (WSL Debian). Outputs `build/mt5867_bsp.elf` and `build/mt5867_bsp.bin`.

## Test
Interactive UART simulation (requires Python `unicorn`):
```sh
python tools/sim_uart.py
```
Automated verification suite (requires Python `unicorn` and `lz4`):
```sh
python tools/run_tests.py
```
To include real firmware image checks (`MBOOT.img`, `boot.img`, `boot_dtb.bin`, `oem.img`), pass the unpacked firmware directory as the first argument or set `MT5867_FW_DIR`.

## Shell Commands (69)
`help`, `version`, `bdinfo`, `memmap`, `get_mmap`, `m2e`, `miu`, `clk`, `chipid`, `pm`, `checkstr`, `dcache`, `cpuinfo`, `psci`, `heap [test]`, `timer [rst]`, `udelay`, `sleep`, `wdt`, `reset`, `riu`, `gpio`, `i2c`, `sar`, `ir`, `pwm`, `emac`, `dhcp`, `ping`, `tftpboot`, `fcie`, `mmc`, `gpt`, `sparse`, `bcb`, `ext4mount`, `ext4ls`, `ext4size`, `ext4load`, `osd`, `logo`, `lz4`, `loadx`, `md`, `mw`, `cp`, `cmp`, `mtest`, `crc32`, `printenv`, `setenv`, `saveenv`, `loadenv`, `ac`, `dc`, `run`, `source`, `bootinfo`, `mbootinfo`, `bootcheck`, `boot`, `rtpm`, `bootm`, `go`, `fdt`, `bootflag`, `uartoff`, `optee`, `quit`.

## On-Device Testing Notes
1. On unlocked development hardware or RAM-loaded via an existing UART console, run `bootcheck -n` first to verify eMMC init, live partition discovery, image load, ramdisk placement, and FDT patching before executing `bootcheck`.
2. Remaining vendor-specific items not included here: FCIEv5 HS200/HS400 timing-table calibration (uses safe 20 MHz SDR bypass mode), MIU0 DDR cold training (performed by `boot1`), USB host stack, panel/TCON/GOP display bring-up, and signed `OP-TEE`/`ARMFW`/`AVB` handoff.
