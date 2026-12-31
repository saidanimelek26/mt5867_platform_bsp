import os
import struct
import sys
import zlib
import lz4.frame
from mt5867_board_sim import MT5867BoardSim
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_SP

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN_PATH = os.path.join(ROOT, "build", "mt5867_bsp.bin")
REAL_BOOT = r"C:\Users\d\.gemini\antigravity\scratch\V8-T221T01-LF1V108_unpacked\partitions\boot.img"
REAL_DTB = r"C:\Users\d\.gemini\antigravity\scratch\V8-T221T01-LF1V108_unpacked\boot_extracted\boot_dtb.bin"

BSS_START = 0x2740C000
BSS_END = 0x2741C000
TTB_ADDR = 0x27418000
EXPECTED_IRQ_SP = 0x29700780 - 0x10000


def make_synthetic_android_boot(dtb_blob):
    page = 2048
    # Dummy ARM32 kernel stub: `bx lr` (never reached past 0x20208000 trap)
    kernel = b"\x1e\xff\x2f\xe1" * 16
    ramdisk = b"RAMDISK-TEST-PAYLOAD" * 8
    hdr = bytearray(page)
    hdr[0:8] = b"ANDROID!"
    struct.pack_into(
        "<10I", hdr, 8,
        len(kernel), 0x20208000,
        len(ramdisk), 0x21200000,
        0, 0,
        0x20208100, page,
        2, 0x16000161,
    )
    cmd = b"console=ttyS0,115200 mt5867_sim=1"
    hdr[64 : 64 + len(cmd)] = cmd
    struct.pack_into("<IQIIQ", hdr, 1632, 0, 0, 1660, len(dtb_blob), 0x22108000)

    def pad_pg(b):
        r = len(b) % page
        return b if r == 0 else b + b"\x00" * (page - r)

    return bytes(hdr) + pad_pg(kernel) + pad_pg(ramdisk) + pad_pg(dtb_blob)


def make_minimal_fdt():
    # Minimal valid FDT v17 with root model="MT5867-SIM"
    strs = b"model\x00"
    val = b"MT5867-SIM\x00\x00"
    dt_struct = struct.pack(">II", 1, 0) + \
                struct.pack(">III", 3, 11, 0) + val + \
                struct.pack(">II", 2, 9)
    rsvmap = b"\x00" * 16
    off_rsv = 40
    off_struct = off_rsv + len(rsvmap)
    off_str = off_struct + len(dt_struct)
    tot = off_str + len(strs)
    hdr = struct.pack(">10I", 0xD00DFEED, tot, off_struct, off_str, off_rsv, 17, 16, 0, len(strs), len(dt_struct))
    return hdr + rsvmap + dt_struct + strs


def main():
    sim = MT5867BoardSim(BIN_PATH)
    sim.mu.mem_write(BSS_START, b"\xaa" * (BSS_END - BSS_START))

    # Prepare LZ4 test payload for TFTP + lz4 -d
    plain_blob = (b"MT5867-LZ4-TFTP-VERIFICATION-" * 40)[:1024]
    lz4_blob = lz4.frame.compress(plain_blob)
    plain_crc = zlib.crc32(plain_blob) & 0xFFFFFFFF
    sim.net_peer.files["payload.lz4"] = lz4_blob

    # Prepare XMODEM payload (300 bytes -> 3 x 128-byte packets = 384 bytes)
    xm_raw = bytes((i * 13 + 7) & 0xFF for i in range(300))
    xm_padded = xm_raw + b"\x1a" * (384 - len(xm_raw))
    xm_crc = zlib.crc32(xm_padded) & 0xFFFFFFFF
    sim.xmodem_payload = xm_raw

    # Prepare tiny ARM32 payload for `go`: movw r0, #0x1337; bx lr
    go_stub = struct.pack("<II", 0xE3010337, 0xE12FFF1E)
    sim.mu.mem_write(0x25600000, go_stub)

    # Prepare synthetic Android boot image in FCIE eMMC at LBA 100
    dtb_blob = open(REAL_DTB, "rb").read() if os.path.isfile(REAL_DTB) else make_minimal_fdt()
    syn_boot = make_synthetic_android_boot(dtb_blob)
    sim.fcie.put_part_data(100, syn_boot)
    syn_blocks = (len(syn_boot) + 511) // 512

    # Also load real boot.img header at 0x25800000 if present
    has_real_boot = os.path.isfile(REAL_BOOT)
    if has_real_boot:
        with open(REAL_BOOT, "rb") as f:
            sim.mu.mem_write(0x25800000, f.read(4096))

    # Write test pattern at 0x25700000 for FCIE write/read roundtrip
    blk_pat = bytes((i * 29 + 5) & 0xFF for i in range(512))
    blk_crc = zlib.crc32(blk_pat) & 0xFFFFFFFF
    sim.mu.mem_write(0x25700000, blk_pat)

    cmds = [
        "version",
        "bdinfo",
        "cpuinfo",
        "heap test",
        "mtest 0x25900000 64",
        "timer",
        "wdt on 10",
        "wdt status",
        "wdt kick",
        "wdt off",
        "riu w16 0x3008 0x1234",
        "riu r16 0x3008",
        "sar 0",
        "sar 9",
        "i2c cfg 4 5",
        "i2c probe 0x50",
        "i2c write 0x50 0x10 0xAB",
        "i2c read 0x50 0x10",
        "mmc init",
        "mmc info",
        "mmc part",
        "mmc write 0x25700000 10 1",
        "mmc read 0x25710000 10 1",
        "cmp 0x25700000 0x25710000 512",
        "crc32 0x25710000 512",
        f"mmc read 0x25000000 100 {syn_blocks}",
        "bootinfo 0x25000000",
        "emac ring 0x40800000",
        "emac dump 2",
        "ping 192.168.1.1 2",
        "tftpboot 0x25400000 payload.lz4",
        f"lz4 -d 0x25400000 0x{len(lz4_blob):x} 0x25410000 0x1000",
        "crc32 0x25410000 1024",
        "loadx 0x25500000",
        "crc32 0x25500000 384",
        "go 0x25600000",
        "setenv k1 hello; setenv k2 $k1; printenv k2",
        "saveenv 0x25A00000",
        "setenv k1 gone",
        "loadenv 0x25A00000",
        "printenv k1",
        "bootflag",
        "optee",
    ]
    if has_real_boot:
        cmds.append("bootinfo 0x25800000")
    cmds += [
        "bootm 0x25000000 -n",
        "fdt 0x22108000",
        "bootm 0x25000000",
    ]

    sim.queue_commands(cmds)
    sim.run(max_insns=120000000)

    out = sim.uart_tx.decode("ascii", "replace")
    print("=== UART0 OUTPUT ===")
    print(out)
    print("=== END OUTPUT ===\n")

    errors = []
    def check(cond, msg):
        if not cond:
            errors.append(msg)
            print(f"  [FAIL] {msg}")
        else:
            print(f"  [PASS] {msg}")

    print("=== VERIFICATION ===")
    check(len(sim.rx_queue) == 0, "All UART RX bytes consumed")
    check(len(sim.gic_writes) == 11, f"GICv2 init 11 writes (got {len(sim.gic_writes)})")
    check(sim.wdt_kicked, "WDT kick registered at RIU 0x3000")
    check(b"\xaa" not in sim.mu.mem_read(BSS_START, BSS_END - BSS_START), "Full .bss zeroed")

    saved = sim.mu.reg_read(UC_ARM_REG_CPSR)
    sim.mu.reg_write(UC_ARM_REG_CPSR, (saved & ~0x1F) | 0x12)
    sp_irq = sim.mu.reg_read(UC_ARM_REG_SP)
    sim.mu.reg_write(UC_ARM_REG_CPSR, saved)
    check(sp_irq == EXPECTED_IRQ_SP, f"SP_IRQ == 0x{EXPECTED_IRQ_SP:08x}")

    ttb0 = struct.unpack("<I", sim.mu.mem_read(TTB_ADDR, 4))[0]
    ttb_rio = struct.unpack("<I", sim.mu.mem_read(TTB_ADDR + 0x1F0 * 4, 4))[0]
    ttb_ram = struct.unpack("<I", sim.mu.mem_read(TTB_ADDR + 0x200 * 4, 4))[0]
    check(ttb0 == 0x27400C02 and ttb_rio == 0x1F000C02 and ttb_ram == 0x20000C0E, "L1 MMU table valid")

    fcie_cmd_ids = [c for c, _ in sim.fcie.cmds_seen]
    for cid in (0, 1, 2, 3, 9, 7, 16, 24, 17, 18, 12):
        check(cid in fcie_cmd_ids, f"FCIEv5 issued CMD{cid}")

    check(sim.bootm_trap == (0, 0xFFFFFFFF, 0x22108000),
          f"bootm Linux ARM32 ABI trap (r0=0, r1=0xffffffff, r2=0x22108000), got {sim.bootm_trap}")

    fdt_magic_unwrapped = struct.unpack(">I", sim.mu.mem_read(0x22108000, 4))[0]
    check(fdt_magic_unwrapped == 0xD00DFEED, f"Unwrapped FDT magic at 0x22108000 == 0x{fdt_magic_unwrapped:08x}")

    for s in [
        "MT5867 BSP 4.0 (MT5867-H1V1-B2-S)",
        "heap test ok (used=0 blocks=1)",
        "mtest ok (64 words @ 0x25900000)",
        "WDT en=1 raw=0x07270e00 rst_flag=1",
        "0x003008: 0x1234",
        "SAR[0]=0xa0",
        "SAR[9]=0xff",
        "i2c 0x50: ACK",
        "i2c[0x50][0x10]=0xab",
        "FCIE eMMC: RCA=1 OCR=0xc0ff8080 HC",
        "dev=fcie0 init=1",
        "equal (512 bytes)",
        f"crc32(0x25710000, 512)=0x{blk_crc:08x}",
        "EMAC0 ring up mem=0x40800000 lb=0",
        "BMCR=0x1140 BMSR=0x786d",
        "ping 192.168.1.1 seq=1 ok",
        "ping 192.168.1.1 seq=2 ok",
        f"tftp payload.lz4 -> 0x25400000 ({len(lz4_blob)} bytes)",
        f"lz4 ok: {len(lz4_blob)} -> 1024 bytes",
        f"crc32(0x25410000, 1024)=0x{plain_crc:08x}",
        "loadx ok: 0x25500000 (384 bytes)",
        f"crc32(0x25500000, 384)=0x{xm_crc:08x}",
        "go 0x25600000 -> 0x00001337",
        "k2=hello",
        "k1=hello",
        "bootm: entry=0x20208000 ramdisk=0x21200000 dtb=0x22108000 (dry-run)",
        "FDT @ 0x22108000",
        "0x1f206704=0x0000eeff (STR)",
        "OP-TEE stub",
    ]:
        check(s in out, f"UART contains {s!r}")

    if has_real_boot:
        check("Android boot image @ 0x25800000 (hdr v2)" in out, "Real TCL boot.img parsed")

    print(f"\nSUMMARY: {len(errors)} failure(s)")
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
