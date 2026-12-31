import os
import re
import struct
import sys
import zlib
import lz4.frame
from mt5867_board_sim import MT5867BoardSim, MBOOT_BASE
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_SP

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN_PATH = os.path.join(ROOT, "build", "mt5867_bsp.bin")
FW_DIR = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("MT5867_FW_DIR", "")
REAL_MBOOT = os.path.join(FW_DIR, "partitions", "MBOOT.img") if FW_DIR else ""
REAL_BOOT = os.path.join(FW_DIR, "partitions", "boot.img") if FW_DIR else ""
REAL_DTB = os.path.join(FW_DIR, "boot_extracted", "boot_dtb.bin") if FW_DIR else ""
REAL_OEM = os.path.join(FW_DIR, "partitions", "oem.img") if FW_DIR else ""

EXPECTED_IRQ_SP = 0x29700780 - 0x10000


def make_synthetic_android_boot(dtb_blob):
    page = 2048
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


def make_test_sparse_image():
    blk_sz = 512
    raw_blk = bytes((i * 7 + 3) & 0xFF for i in range(blk_sz))
    fill_val = 0xDEADBEEF
    fill_blk = struct.pack("<I", fill_val) * (blk_sz // 4)
    zero_blk = b"\x00" * blk_sz
    expected = raw_blk + fill_blk + zero_blk

    c_raw = struct.pack("<HHII", 0xCAC1, 0, 1, 12 + blk_sz) + raw_blk
    c_fill = struct.pack("<HHII", 0xCAC2, 0, 1, 12 + 4) + struct.pack("<I", fill_val)
    c_dc = struct.pack("<HHII", 0xCAC3, 0, 1, 12)
    hdr = struct.pack("<IHHHHIIII", 0xED26FF3A, 1, 0, 28, 12, blk_sz, 3, 3, 0)
    return hdr + c_raw + c_fill + c_dc, expected


def main():
    sim = MT5867BoardSim(BIN_PATH)
    bss_start_ofs, bss_end_ofs = struct.unpack_from("<II", sim.fw, 0x48)
    bss_start = MBOOT_BASE + bss_start_ofs
    bss_end = MBOOT_BASE + bss_end_ofs
    sim.mu.mem_write(bss_start, b"\xaa" * (bss_end - bss_start))

    plain_blob = (b"MT5867-LZ4-TFTP-VERIFICATION-" * 40)[:1024]
    lz4_blob = lz4.frame.compress(plain_blob)
    plain_crc = zlib.crc32(plain_blob) & 0xFFFFFFFF
    sim.net_peer.files["payload.lz4"] = lz4_blob

    xm_raw = bytes((i * 13 + 7) & 0xFF for i in range(300))
    xm_padded = xm_raw + b"\x1a" * (384 - len(xm_raw))
    xm_crc = zlib.crc32(xm_padded) & 0xFFFFFFFF
    sim.xmodem_payload = xm_raw

    go_stub = struct.pack("<II", 0xE3010337, 0xE12FFF1E)
    sim.mu.mem_write(0x25600000, go_stub)

    dtb_blob = open(REAL_DTB, "rb").read() if (REAL_DTB and os.path.isfile(REAL_DTB)) else make_minimal_fdt()
    syn_boot = make_synthetic_android_boot(dtb_blob)
    sim.fcie.put_part_data(100, syn_boot)
    syn_blocks = (len(syn_boot) + 511) // 512

    has_real_boot = bool(REAL_BOOT) and os.path.isfile(REAL_BOOT)
    if has_real_boot:
        with open(REAL_BOOT, "rb") as f:
            sim.mu.mem_write(0x25800000, f.read(4096))

    has_real_mboot = bool(REAL_MBOOT) and os.path.isfile(REAL_MBOOT)
    if has_real_mboot:
        with open(REAL_MBOOT, "rb") as f:
            mb = f.read()
        sim.mu.mem_write(0x25D00000, mb[:0x300])
        sim.mu.mem_write(0x25D10000, mb[0x292400 : 0x292400 + 0x1000])

    has_real_oem = bool(REAL_OEM) and os.path.isfile(REAL_OEM)
    oem_lba = 4096
    if has_real_oem:
        with open(REAL_OEM, "rb") as f:
            sim.fcie.put_part_data(oem_lba, f.read())

    blk_pat = bytes((i * 29 + 5) & 0xFF for i in range(512))
    blk_crc = zlib.crc32(blk_pat) & 0xFFFFFFFF
    sim.mu.mem_write(0x25700000, blk_pat)

    sp_img, sp_expected = make_test_sparse_image()
    sp_crc = zlib.crc32(sp_expected) & 0xFFFFFFFF
    sim.mu.mem_write(0x25E00000, sp_img)

    script_txt = (
        b"# upgrade script test\n"
        b"setenv src_ok 1\n"
        b"printenv src_ok\n"
        b"%\n"
        b"setenv should_not_run 1\n"
    )
    sim.mu.mem_write(0x25F00000, script_txt + b"\x00")

    cmds = [
        "version",
        "bdinfo",
        "cpuinfo",
        "clk",
        "pm",
        "pm pm51",
        "checkstr",
        "miu",
        "miu flush",
        "get_mmap MI_BOOTLOGO_BUF",
        "m2e EMAC_MEM",
        "printenv EMAC_MEM_ADR",
        "dcache clean 0x25700000 512",
        "dcache inv 0x25700000 512",
        "psci",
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
        "ir",
        "pwm set 2 0x1000 0x0800",
        "i2c cfg 4 5",
        "i2c probe 0x50",
        "i2c write 0x50 0x10 0xAB",
        "i2c read 0x50 0x10",
        "mmc init",
        "mmc info",
        "mmc part",
        "fcie extcsd",
        "fcie switch 183 2",
        "fcie cifd w 0x25700000 64",
        "fcie cifd r 0x25720000 64",
        "cmp 0x25700000 0x25720000 64",
        "mmc write 0x25700000 10 1",
        "mmc read 0x25710000 10 1",
        "cmp 0x25700000 0x25710000 512",
        "crc32 0x25710000 512",
        "mmc erase.p vbmeta 4",
        "gpt write",
        "gpt info",
        "gpt find boot",
        "sparse info 0x25E00000",
        "sparse ram 0x25E00000 0x25E10000 0x4000",
        "crc32 0x25E10000 1536",
        "sparse mmc 0x25E00000 60 16",
        "mmc read 0x25E20000 60 3",
        "cmp 0x25E10000 0x25E20000 1536",
        "bcb set 80 boot-recovery --wipe_cache",
        "bcb read 80",
        "bcb clr 80",
        "osd create 0x426FD000 64 32",
        "osd pixel 1 1 0xFF112233",
        "osd rect 4 4 8 8 0xFF445566",
        "osd progress 50",
        "md 0x426FD104 1",
        f"mmc read 0x25000000 100 {syn_blocks}",
        "bootinfo 0x25000000",
        "emac ring 0x40800000",
        "emac dump 2",
        "emac autoneg 2",
        "emac ebist 4",
        "emac edump 2",
        "dhcp",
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
        "ac mt5867_test 42",
        "dc SD_CONFIG",
        "source 0x25F00000",
        "bootflag",
        "optee",
    ]
    if has_real_boot:
        cmds.append("bootinfo 0x25800000")
    if has_real_mboot:
        cmds += [
            "mbootinfo 0x25D00000",
            "logo 0x25D10000 4096",
        ]
    if has_real_oem:
        cmds += [
            f"ext4mount {oem_lba}",
            "ext4ls /",
            "ext4size /oem.prop",
            "ext4load 0x25B00000 /oem.prop",
        ]
    cmds += [
        "bootm 0x25000000 -n",
        "fdt ls 0x22108000",
        "fdt patch 0x22108000 0x10000 0x21200000 0x21200100",
        "fdt info 0x22108000",
        "bootm 0x25000000",
    ]

    sim.queue_commands(cmds)
    sim.run(max_insns=200000000)

    out = sim.uart_tx.decode("ascii", "replace")
    print("=== UART0 OUTPUT ===")
    print(out)
    print("=== END OUTPUT ===\n")

    # Separate exception-handler test: execute `svc #0` via `go`
    exc_sim = MT5867BoardSim(BIN_PATH)
    exc_sim.mu.mem_write(0x25600000, struct.pack("<I", 0xEF000000))
    exc_sim.queue_commands(["go 0x25600000"])
    exc_sim.run(max_insns=50000000)
    exc_out = exc_sim.uart_tx.decode("ascii", "replace")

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
    check(sim.miu_flush_count > 0, f"MIU pipe flush exercised ({sim.miu_flush_count}x)")
    check(len(sim.ephy_writes) == 8, f"EMAC EPHY 8 RIU init writes (got {len(sim.ephy_writes)})")
    check(0x84000000 in sim.psci_calls, "PSCI SMC 0x84000000 trapped")
    check(b"\xaa" not in sim.mu.mem_read(bss_start, bss_end - bss_start), "Full .bss zeroed")

    saved = sim.mu.reg_read(UC_ARM_REG_CPSR)
    sim.mu.reg_write(UC_ARM_REG_CPSR, (saved & ~0x1F) | 0x12)
    sp_irq = sim.mu.reg_read(UC_ARM_REG_SP)
    sim.mu.reg_write(UC_ARM_REG_CPSR, saved)
    check(sp_irq == EXPECTED_IRQ_SP, f"SP_IRQ == 0x{EXPECTED_IRQ_SP:08x}")

    m_ttb = re.search(r"L1 TTB:\s+0x([0-9a-fA-F]+)", out)
    ttb_addr = int(m_ttb.group(1), 16) if m_ttb else 0
    ttb0 = struct.unpack("<I", sim.mu.mem_read(ttb_addr, 4))[0] if ttb_addr else 0
    ttb_rio = struct.unpack("<I", sim.mu.mem_read(ttb_addr + 0x1F0 * 4, 4))[0] if ttb_addr else 0
    ttb_ram = struct.unpack("<I", sim.mu.mem_read(ttb_addr + 0x200 * 4, 4))[0] if ttb_addr else 0
    check(ttb0 == 0x27400C02 and ttb_rio == 0x1F000C02 and ttb_ram == 0x20000C0E, "L1 MMU table valid")

    fcie_cmd_ids = [c for c, _ in sim.fcie.cmds_seen]
    for cid in (0, 1, 2, 3, 6, 7, 8, 9, 12, 16, 17, 18, 24):
        check(cid in fcie_cmd_ids, f"FCIEv5 issued CMD{cid}")

    check(sim.bootm_trap == (0, 0xFFFFFFFF, 0x22108000),
          f"bootm Linux ARM32 ABI trap (r0=0, r1=0xffffffff, r2=0x22108000), got {sim.bootm_trap}")

    fdt_magic_unwrapped = struct.unpack(">I", sim.mu.mem_read(0x22108000, 4))[0]
    check(fdt_magic_unwrapped == 0xD00DFEED, f"Unwrapped FDT magic at 0x22108000 == 0x{fdt_magic_unwrapped:08x}")

    check("*** EXCEPTION: SWI ***" in exc_out and "dfsr=" in exc_out and exc_sim.reached_wfi,
          "ARM32 exception vector dump + halt verified")

    for s in [
        "MT5867 BSP 5.0 (MT5867-H1V1-B2-S)",
        "ChipID=0x00ec ver=0x01 rev=0x02",
        "PM: wakeup_src=0x05 wakeup_flag=0x0000eeff (MATCH)",
        "STR resume valid: entry=0x20208000",
        "MIU pipe flushed",
        "MI_BOOTLOGO_BUF: off=0x226fd000 phys=0x426fd000 len=0x00400000",
        "EMAC_MEM_ADR=0x40800000",
        "dcache clean 0x25700000 +512 ok",
        "dcache inv 0x25700000 +512 ok",
        "PSCI(0x84000000) -> 0x00010000",
        "heap test ok (used=0 blocks=1)",
        "mtest ok (64 words @ 0x25900000)",
        "WDT en=1 raw=0x07270e00 rst_flag=1",
        "0x003008: 0x1234",
        "SAR[0]=0xa0",
        "SAR[9]=0xff",
        "key=0x46",
        "PWM[2] @ 0x1f206620: period=0x1000 duty=0x0800 ctrl=0x0001",
        "i2c 0x50: ACK",
        "i2c[0x50][0x10]=0xab",
        "FCIE eMMC: RCA=1 OCR=0xc0ff8080 HC",
        "EXT_CSD: rev=7",
        "FCIE CMD6[183]=0x02 ok",
        "equal (64 bytes)",
        "equal (512 bytes)",
        f"crc32(0x25710000, 512)=0x{blk_crc:08x}",
        "GPT valid: entries=64",
        "GPT[boot]:",
        "Sparse v1.0 @ 0x25e00000 blk_sz=512 blks=3 chunks=3",
        f"crc32(0x25e10000, 1536)=0x{sp_crc:08x}",
        "equal (1536 bytes)",
        "BCB @ lba=80 cmd='boot-recovery' status='' recovery='--wipe_cache'",
        "mmc erase.p vbmeta (4 blks) ok",
        "OSD created: fb=0x426fd000 64x32 ARGB8888",
        "OSD progress: 50%",
        "0x426fd104: 0xff112233",
        "EMAC0 ring up mem=0x40800000 lb=0",
        "BMCR=0x1140 BMSR=0x786d",
        "EMAC0 PHY[2] link up: 100 Mbps FD",
        "EMAC0 BIST: 4/4 loopback frames ok",
        "EMAC0 PHY[2] regs [0..31]:",
        "DHCP ok: ip=192.168.1.77 server=192.168.1.1",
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
        "mt5867_test=42",
        "src_ok=1",
        "source @ 0x25f00000: 2 line(s) run",
        "bootm: entry=0x20208000 ramdisk=0x21200000 dtb=0x22108000 (dry-run)",
        "FDT patched @ 0x22108000",
        "bootargs:   console=ttyS0,115200",
        "0x1f206704=0x0000eeff (STR)",
        "OP-TEE stub",
    ]:
        check(s in out, f"UART contains {s!r}")

    if has_real_boot:
        check("Android boot image @ 0x25800000 (hdr v2)" in out, "Real TCL boot.img parsed")
    if has_real_mboot:
        check("MBOOT chunk @ 0x25d00000 (magic=0x0000b007" in out, "Real MBOOT.img chunk header parsed")
        check("ver:   MBOT-1106.0.10.:1426731$" in out, "Real MBOOT.img version banner parsed")
        check("JPEG @ 0x25d10000: JFIF 720x480 prec=8 comps=3" in out, "Real MBOOT.img embedded JFIF parsed")
    if has_real_oem:
        check("ext4 mounted lba=4096 blk=4096" in out, "Real TCL oem.img ext4 mounted")
        check("oem.prop" in out, "Real oem.img /oem.prop listed")
        check("ext4load /oem.prop -> 0x25b00000" in out, "Real oem.img /oem.prop loaded to RAM")
        oem_loaded = bytes(sim.mu.mem_read(0x25B00000, 64))
        check(b"ro." in oem_loaded or b"#" in oem_loaded, f"Loaded oem.prop has valid ASCII props ({oem_loaded[:32]!r})")

    print(f"\nSUMMARY: {len(errors)} failure(s)")
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
