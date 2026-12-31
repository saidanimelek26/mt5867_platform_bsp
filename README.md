# mt5867_platform_bsp

Bare-metal ARM32 bootloader/BSP (`v4.0`) for MediaTek MT9221 / MT5867 (`MT5867-H1V1-B2-S`, reference firmware `V8-T221T01-LF1V108`).

Warning: this codebase does not implement vendor `SECURITY_BOOT` / `OP-TEE` / `AVB` signing and must not be flashed to `MBOOT` on locked retail hardware. Test via `tools/sim_uart.py` or RAM-load on unlocked development hardware.

## Layout
- `arch/arm/start.S` - ARM32 vectors, SVC setup, CP15 init, D-cache invalidation, `.bss` zeroing, IRQ stack switch, CP15 register readers.
- `board/mt5867/mt5867.lds` - Linker script at `0x27400000` (36 MiB window, 16 KiB aligned `.bss`, 1 MiB heap).
- `board/mt5867/mt5867_gic.c` - GICv2 distributor and CPU interface init (`0x16001000`, `0x16002000`).
- `board/mt5867/mt5867_timer.c` - PIU 12 MHz Timer0/Timer1, `udelay`/`mdelay`, watchdog (`0x3000..0x300A`), software reset (`0x2E5C = 0x79`).
- `board/mt5867/mt5867_mmu.c` - ARMv7 L1 1 MiB section page-table builder and `.rel.dyn` relocation helper.
- `board/mt5867/mt5867_board.c` - 7-stage `init_sequence`, `g_gd`, heap/env/mmc init, shell loop.
- `drivers/mt5867_uart.c` - 16550 UART0 (`0x1F201300`, reg-shift 3), `kprintf`, readline, UART pad disable (`0x1C24`).
- `drivers/mt5867_gpio.c` - 140-pin GPIO driver backed by `include/mt5867_gpio_table.h`.
- `drivers/mt5867_i2c.c` - GPIO bit-banged I2C master.
- `drivers/mt5867_sar.c` - 8-channel SAR ADC (`0x1F002800`, RIU `0x1480..0x148E`).
- `drivers/mt5867_emac.c` - EMAC0 (`0x1F204000`) split-16 regs, SA1..SA4 MAC filters, Clause-22 MDIO read/write, 128-descriptor RX ring and TX submit.
- `drivers/mt5867_fcie.c` - FCIEv5 eMMC driver (`0x1F222600`) with reset, event clear, CIFC command/response FIFO, card init (`CMD0/1/2/3/9/7/16`), and MIU DMA read/write (`CMD17/18/12/24`).
- `lib/` - Freestanding `libc`, `kvsnprintf`, IEEE CRC32, LZ4 block/frame decompressor, first-fit coalescing `kmalloc`/`kfree`.
- `common/` - CRC32 environment (`env.c`), MMC/partition I/O (`mmc.c`), ARP/IPv4/ICMP/UDP/TFTP stack (`net.c`), XMODEM-CRC receiver (`xmodem.c`), Android boot v0-v2 / `DT_TABLE` / `FDT` loader and `bootm`/`go` handoff (`image.c`), interactive shell (`shell.c`).
- `tools/mt5867_board_sim.py` - Unicorn ARM32 virtual board (DRAM, GICv2, RIU, UART0, PIU, WDT, GPIO+I2C EEPROM, SAR, FCIEv5 eMMC DMA, EMAC0 + ARP/ICMP/TFTP peer, XMODEM sender).
- `tools/sim_uart.py` - Interactive UART0 console runner.
- `tools/run_tests.py` - End-to-end automated verification suite.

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

## Shell Commands (41)
`help`, `version`, `bdinfo`, `memmap`, `cpuinfo`, `heap [test]`, `timer [rst]`, `udelay`, `sleep`, `wdt`, `reset`, `riu`, `gpio`, `i2c`, `sar`, `emac`, `ping`, `tftpboot`, `fcie`, `mmc`, `lz4`, `loadx`, `md`, `mw`, `cp`, `cmp`, `mtest`, `crc32`, `printenv`, `setenv`, `saveenv`, `loadenv`, `run`, `bootinfo`, `bootm`, `go`, `fdt`, `bootflag`, `uartoff`, `optee`, `quit`.

## Remaining Hardware Bring-up Items
- Cold UART0 clock/divisor setup (currently relies on `boot1`).
- FCIEv5 HS200/DDR timing calibration and clock-mux tuning on silicon.
- MIU0 DDR controller training and panel/TCON/GOP display bring-up.
- Signed `OP-TEE` / `ARMFW` / `AVB` handoff (stub only).
