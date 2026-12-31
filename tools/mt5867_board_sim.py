import os
import struct
import sys
from collections import deque
from unicorn import (
    Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE,
    UC_HOOK_CODE, UC_HOOK_INTR, UC_PROT_ALL,
)
from unicorn.arm_const import (
    UC_ARM_REG_SP, UC_ARM_REG_CPSR, UC_ARM_REG_PC, UC_ARM_REG_LR,
    UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
)

LOW_DRAM_BASE = 0x20000000
LOW_DRAM_SIZE = 0x04000000
HIGH_DRAM_BASE = 0x25000000
HIGH_DRAM_SIZE = 0x05000000
EMAC_DRAM_BASE = 0x40800000
EMAC_DRAM_SIZE = 0x00100000
BOOTLOGO_DRAM_BASE = 0x42600000
BOOTLOGO_DRAM_SIZE = 0x00600000
GIC_BASE = 0x16001000
GIC_SIZE = 0x00005000
RIU_BASE = 0x1F000000
RIU_SIZE = 0x00400000
MBOOT_BASE = 0x27400000


def inet_csum(data):
    if len(data) & 1:
        data = data + b"\x00"
    s = 0
    for i in range(0, len(data), 2):
        s += (data[i] << 8) | data[i + 1]
    while s >> 16:
        s = (s & 0xFFFF) + (s >> 16)
    return (~s) & 0xFFFF


def crc16_ccitt(data):
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def build_xmodem_stream(payload):
    out = bytearray()
    seq = 1
    for off in range(0, len(payload), 128):
        blk = payload[off : off + 128]
        if len(blk) < 128:
            blk = blk + b"\x1a" * (128 - len(blk))
        crc = crc16_ccitt(blk)
        out.append(0x01)
        out.append(seq & 0xFF)
        out.append((~seq) & 0xFF)
        out.extend(blk)
        out.append((crc >> 8) & 0xFF)
        out.append(crc & 0xFF)
        seq = (seq + 1) & 0xFF
    out.append(0x04)
    return bytes(out)


class VirtualI2CEeprom:
    def __init__(self, addr7=0x50):
        self.addr7 = addr7
        self.mem = bytearray(256)
        self.scl = 1
        self.sda = 1
        self.sda_drive_low = False
        self.state = "IDLE"
        self.bit_cnt = 0
        self.shift = 0
        self.reg_ptr = 0
        self.rw = 0
        self.expect_reg = True

    def update(self, scl_high, sda_high):
        prev_scl, prev_sda = self.scl, self.sda
        self.scl = 1 if scl_high else 0
        self.sda = 1 if sda_high else 0

        if prev_scl == 1 and self.scl == 1:
            if prev_sda == 1 and self.sda == 0:
                self.state = "ADDR"
                self.bit_cnt = 0
                self.shift = 0
                self.sda_drive_low = False
                return
            if prev_sda == 0 and self.sda == 1:
                self.state = "IDLE"
                self.sda_drive_low = False
                return

        if prev_scl == 0 and self.scl == 1:
            if self.state in ("ADDR", "WRITE"):
                if self.bit_cnt < 8:
                    self.shift = ((self.shift << 1) | self.sda) & 0xFF
                    self.bit_cnt += 1
                else:
                    self.bit_cnt = 0
                    if self.state == "ADDR":
                        if (self.shift >> 1) == self.addr7:
                            self.rw = self.shift & 1
                            if self.rw == 1:
                                self.state = "READ"
                                self.shift = self.mem[self.reg_ptr]
                            else:
                                self.state = "WRITE"
                                self.expect_reg = True
                        else:
                            self.state = "IDLE"
                    elif self.state == "WRITE":
                        if self.expect_reg:
                            self.reg_ptr = self.shift
                            self.expect_reg = False
                        else:
                            self.mem[self.reg_ptr] = self.shift
                            self.reg_ptr = (self.reg_ptr + 1) & 0xFF
                        self.shift = 0
            elif self.state == "READ":
                if self.bit_cnt < 8:
                    self.bit_cnt += 1
                else:
                    self.bit_cnt = 0
                    if self.sda == 0:
                        self.reg_ptr = (self.reg_ptr + 1) & 0xFF
                        self.shift = self.mem[self.reg_ptr]
                    else:
                        self.state = "IDLE"

        if prev_scl == 1 and self.scl == 0:
            if self.state in ("ADDR", "WRITE"):
                if self.bit_cnt == 8:
                    if self.state == "ADDR":
                        self.sda_drive_low = ((self.shift >> 1) == self.addr7)
                    else:
                        self.sda_drive_low = True
                else:
                    self.sda_drive_low = False
            elif self.state == "READ":
                if self.bit_cnt < 8:
                    bit = (self.shift >> (7 - self.bit_cnt)) & 1
                    self.sda_drive_low = (bit == 0)
                else:
                    self.sda_drive_low = False
            else:
                self.sda_drive_low = False


class VirtualFCIE:
    def __init__(self, emmc_size_mb=8):
        self.disk = bytearray(emmc_size_mb * 1024 * 1024)
        self.regs = {}
        self.cifc = [0] * 16
        self.cifd = [0] * 256
        self.ext_csd = bytearray(512)
        self.ext_csd[179] = 0x48
        self.ext_csd[183] = 2
        self.ext_csd[185] = 1
        self.ext_csd[192] = 7
        self.ext_csd[226] = 32
        struct.pack_into("<I", self.ext_csd, 212, len(self.disk) // 512)
        self.last_cmd = 0
        self.last_arg = 0
        self.cmds_seen = []
        self.miu_dma_addrs = []

    def put_part_data(self, lba, data):
        off = lba * 512
        end = off + len(data)
        if end > len(self.disk):
            self.disk.extend(b"\x00" * (end - len(self.disk)))
            struct.pack_into("<I", self.ext_csd, 212, len(self.disk) // 512)
        self.disk[off:end] = data

    def write_cifd16(self, off, val):
        idx = off >> 2
        if 0 <= idx < len(self.cifd):
            self.cifd[idx] = val & 0xFFFF

    def read_cifd16(self, off):
        idx = off >> 2
        if 0 <= idx < len(self.cifd):
            return self.cifd[idx]
        return 0

    def write16(self, uc, off, val):
        val &= 0xFFFF
        if off == 0x00:
            cur = self.regs.get(0x00, 0)
            self.regs[0x00] = cur & (~val & 0xFFFF)
            return
        if off == 0xFC:
            self.regs[0xFC] = (val & 1) | (0x0000 if (val & 1) else 0x000E)
            return
        if 0x80 <= off < 0xC0:
            idx = (off - 0x80) >> 2
            self.cifc[idx] = val
            return
        self.regs[off] = val
        if off == 0x30 and (val & 0x40):
            self._execute_job(uc, val)

    def read16(self, off):
        if 0x80 <= off < 0xC0:
            return self.cifc[(off - 0x80) >> 2]
        return self.regs.get(off, 0)

    def _set_rsp(self, rsp_bytes):
        for i in range(0, len(rsp_bytes), 2):
            lo = rsp_bytes[i]
            hi = rsp_bytes[i + 1] if (i + 1) < len(rsp_bytes) else 0
            self.cifc[i >> 1] = lo | (hi << 8)

    def _execute_job(self, uc, sd_ctrl):
        evt = self.regs.get(0x00, 0)
        if sd_ctrl & 0x04:
            cmd = self.cifc[0] & 0x3F
            arg = ((self.cifc[0] >> 8) << 24) | ((self.cifc[1] & 0xFF) << 16) | \
                  (self.cifc[1] & 0xFF00) | (self.cifc[2] & 0xFF)
            self.last_cmd = cmd
            self.last_arg = arg
            self.cmds_seen.append((cmd, arg))
            if cmd == 1:
                self._set_rsp(bytes([0x3F, 0xC0, 0xFF, 0x80, 0x80]))
            elif cmd == 2:
                self._set_rsp(bytes([0x3F, 0x15, 0x01, 0x00, 0x4D, 0x54, 0x35, 0x38,
                                     0x36, 0x37, 0x00, 0x11, 0x22, 0x33, 0x44, 0x01]))
            elif cmd == 9:
                self._set_rsp(bytes([0x3F, 0xD0, 0x27, 0x01, 0x32, 0x0F, 0x59, 0x03,
                                     0xFF, 0xFF, 0xFF, 0xEF, 0x8A, 0x40, 0x40, 0x01]))
            elif cmd == 6:
                if (arg >> 24) == 3:
                    idx = (arg >> 16) & 0xFF
                    val = (arg >> 8) & 0xFF
                    if idx < len(self.ext_csd):
                        self.ext_csd[idx] = val
                self._set_rsp(bytes([cmd, 0x00, 0x00, 0x09, 0x00]))
            elif cmd in (3, 7, 8, 12, 16, 17, 18, 24):
                self._set_rsp(bytes([cmd, 0x00, 0x00, 0x09, 0x00]))
            evt |= 0x02

        if sd_ctrl & 0x08:
            dma_addr = (self.regs.get(0x10, 0) << 16) | self.regs.get(0x0C, 0)
            dma_len = (self.regs.get(0x18, 0) << 16) | self.regs.get(0x14, 0)
            self.miu_dma_addrs.append(dma_addr)
            cpu_addr = (dma_addr + 0x20000000) if dma_addr < 0x20000000 else dma_addr
            if self.last_cmd == 8 and (sd_ctrl & 0x10) == 0:
                uc.mem_write(cpu_addr, bytes(self.ext_csd[:dma_len]))
            else:
                lba = self.last_arg
                off = lba * 512
                if sd_ctrl & 0x10:
                    data = bytes(uc.mem_read(cpu_addr, dma_len))
                    if off + dma_len <= len(self.disk):
                        self.disk[off : off + dma_len] = data
                else:
                    if off + dma_len <= len(self.disk):
                        uc.mem_write(cpu_addr, bytes(self.disk[off : off + dma_len]))
            evt |= 0x01

        self.regs[0x00] = evt
        self.regs[0x34] = 0x0010 if ((sd_ctrl & 0x04) and self.last_cmd == 1) else 0
        self.regs[0x30] = sd_ctrl & ~0x40


class VirtualNetPeer:
    def __init__(self, server_ip="192.168.1.1", server_mac=b"\x02\x00\x00\x00\x00\x01",
                 lease_ip="192.168.1.77"):
        self.ip = bytes(int(x) for x in server_ip.split("."))
        self.lease_ip = bytes(int(x) for x in lease_ip.split("."))
        self.mac = server_mac
        self.files = {}
        self.tftp_dir = None
        self.active_tftp = None

    def _get_file(self, name):
        if name in self.files:
            return self.files[name]
        if self.tftp_dir:
            fp = os.path.join(self.tftp_dir, os.path.basename(name))
            if os.path.isfile(fp):
                with open(fp, "rb") as f:
                    return f.read()
        return None

    def _handle_dhcp(self, src_mac, payload):
        if len(payload) < 244:
            return []
        op, htype, hlen, _ = struct.unpack_from("BBBB", payload, 0)
        xid = payload[4:8]
        cookie = struct.unpack_from(">I", payload, 236)[0]
        if op != 1 or cookie != 0x63825363:
            return []
        msg_type = 0
        i = 240
        while i < len(payload):
            code = payload[i]
            i += 1
            if code == 0xFF:
                break
            if code == 0x00:
                continue
            if i >= len(payload):
                break
            olen = payload[i]
            i += 1
            if code == 53 and olen == 1 and i < len(payload):
                msg_type = payload[i]
            i += olen
        if msg_type == 1:
            reply_type = 2
        elif msg_type == 3:
            reply_type = 5
        else:
            return []

        pkt = bytearray(304)
        pkt[0] = 2
        pkt[1] = htype
        pkt[2] = hlen
        pkt[4:8] = xid
        pkt[16:20] = self.lease_ip
        pkt[20:24] = self.ip
        pkt[28:44] = payload[28:44]
        struct.pack_into(">I", pkt, 236, 0x63825363)
        opts = bytes([53, 1, reply_type, 54, 4]) + self.ip + bytes([0xFF])
        pkt[240 : 240 + len(opts)] = opts
        return [self._wrap_udp(src_mac, b"\xff\xff\xff\xff", 67, 68, bytes(pkt))]

    def handle_tx(self, frame):
        if len(frame) < 14:
            return []
        eth_type = struct.unpack_from(">H", frame, 12)[0]
        src_mac = frame[6:12]
        if eth_type == 0x0806 and len(frame) >= 42:
            op = struct.unpack_from(">H", frame, 20)[0]
            spa = frame[28:32]
            tpa = frame[38:42]
            if op == 1 and tpa == self.ip:
                reply = src_mac + self.mac + b"\x08\x06" + \
                        struct.pack(">HHBBH", 1, 0x0800, 6, 4, 2) + \
                        self.mac + self.ip + src_mac + spa
                return [reply]
        elif eth_type == 0x0800 and len(frame) >= 34:
            proto = frame[23]
            src_ip = frame[26:30]
            dst_ip = frame[30:34]
            if proto == 17 and len(frame) >= 42:
                sport, dport, ulen, _ = struct.unpack_from(">HHHH", frame, 34)
                payload = frame[42 : 34 + ulen]
                if dport == 67 and sport == 68:
                    return self._handle_dhcp(src_mac, payload)
                if dst_ip == self.ip and len(payload) >= 2:
                    op = struct.unpack_from(">H", payload, 0)[0]
                    if dport == 69 and op == 1:
                        fname = payload[2:].split(b"\x00", 1)[0].decode("ascii", "ignore")
                        data = self._get_file(fname)
                        if data is None:
                            err = struct.pack(">HH", 5, 1) + b"Not found\x00"
                            return [self._wrap_udp(src_mac, src_ip, 50069, sport, err)]
                        self.active_tftp = (data, src_mac, src_ip, sport)
                        return [self._tftp_block(1)]
                    elif op == 4 and self.active_tftp is not None:
                        blk = struct.unpack_from(">H", payload, 2)[0]
                        data = self.active_tftp[0]
                        if blk * 512 <= len(data):
                            return [self._tftp_block(blk + 1)]
                        self.active_tftp = None
            elif proto == 1 and dst_ip == self.ip:
                icmp = frame[34:]
                if len(icmp) >= 8 and icmp[0] == 8:
                    body = bytearray(icmp)
                    body[0] = 0
                    body[2] = 0
                    body[3] = 0
                    cs = inet_csum(body)
                    struct.pack_into(">H", body, 2, cs)
                    return [self._wrap_ipv4(src_mac, src_ip, 1, bytes(body))]
        return []

    def _tftp_block(self, blk):
        data, dmac, dip, dport = self.active_tftp
        off = (blk - 1) * 512
        chunk = data[off : off + 512]
        pkt = struct.pack(">HH", 3, blk) + chunk
        return self._wrap_udp(dmac, dip, 50069, dport, pkt)

    def _wrap_ipv4(self, dmac, dip, proto, payload):
        tot = 20 + len(payload)
        ip = bytearray(struct.pack(">BBHHHBBH4s4s", 0x45, 0, tot, 1, 0, 64, proto, 0, self.ip, dip))
        struct.pack_into(">H", ip, 10, inet_csum(ip))
        return dmac + self.mac + b"\x08\x00" + bytes(ip) + payload

    def _wrap_udp(self, dmac, dip, sport, dport, payload):
        udp = struct.pack(">HHHH", sport, dport, 8 + len(payload), 0) + payload
        return self._wrap_ipv4(dmac, dip, 17, udp)


class MT5867BoardSim:
    def __init__(self, bin_path, on_uart_tx=None, interactive_stdin=False):
        with open(bin_path, "rb") as f:
            self.fw = f.read()

        self.on_uart_tx = on_uart_tx
        self.interactive_stdin = interactive_stdin
        self.uart_tx = bytearray()
        self.rx_queue = deque()
        self.xmodem_payload = None
        self.xmodem_sent = False

        self.gic_writes = []
        self.gic_regs = {0x1600141C: 0xAABBCCDD}
        self.piu_writes = []
        self.timer0_ticks = 100
        self.timer1_ticks = 240000
        self.sw_reset_val = None
        self.wdt_kicked = False
        self.miu_flush_count = 0
        self.ephy_writes = set()
        self.psci_calls = []
        self.fcie_clk_writes = []
        self.fcie_pll_writes = 0
        self.fcie_mux_writes = set()
        self.pm51_boot_key = 0
        self.pm51_base_hi = 0
        self.bootm_cpsr = 0

        self.emac_writes = {}
        self.emac_man_cmds = []
        self.emac_last_man = 0
        self.emac_man_read_val = 0
        self.emac_rbqp = 0
        self.emac_rx_push_idx = 0
        self.emac_tar = 0
        self.emac_ctl = 0
        self.phy_regs = {
            (2, 0): 0x1140,
            (2, 1): 0x786D,
            (2, 2): 0x1111,
            (2, 3): 0x2222,
            (2, 4): 0x01E1,
            (2, 5): 0x45E1,
        }
        self.gpio_0494 = 0x33

        self.fcie = VirtualFCIE(emmc_size_mb=8)
        self.net_peer = VirtualNetPeer()
        self.i2c_eeprom = VirtualI2CEeprom(0x50)
        self.reached_wfi = False
        self.bootm_trap = None
        self.idle_lsr_polls = 0

        self.mu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        self.mu.mem_map(LOW_DRAM_BASE, LOW_DRAM_SIZE, UC_PROT_ALL)
        self.mu.mem_map(HIGH_DRAM_BASE, HIGH_DRAM_SIZE, UC_PROT_ALL)
        self.mu.mem_map(EMAC_DRAM_BASE, EMAC_DRAM_SIZE, UC_PROT_ALL)
        self.mu.mem_map(BOOTLOGO_DRAM_BASE, BOOTLOGO_DRAM_SIZE, UC_PROT_ALL)
        self.mu.mem_map(GIC_BASE, GIC_SIZE, UC_PROT_ALL)
        self.mu.mem_map(RIU_BASE, RIU_SIZE, UC_PROT_ALL)

        self.mu.mem_write(MBOOT_BASE, self.fw)
        self.mu.mem_write(0x1F001C24, struct.pack("<I", 0x0000FFFF))
        self.mu.mem_write(0x1F003C00, struct.pack("<H", 0x00EC))
        self.mu.mem_write(0x1F003C04, struct.pack("<H", 0x0201))
        self.mu.mem_write(0x1F001D48, struct.pack("<I", 0x000025C1))
        self.mu.mem_write(0x25C00000, struct.pack("<II", 0x4D535452, 0x20208000))
        self.mu.mem_write(0x1F206700, struct.pack("<H", 0x0500))
        self.mu.mem_write(0x1F206704, struct.pack("<I", 0x0000EEFF))
        self.mu.mem_write(0x1F203140, struct.pack("<H", 0x1000))
        self.mu.mem_write(0x1F007840, struct.pack("<H", 0x0001))
        self.mu.mem_write(0x1F007850, struct.pack("<H", 0x0046))
        self.mu.mem_write(0x1F002844, bytes([0x03]))
        self.mu.mem_write(0x1F002900, struct.pack("<H", 0x0280))
        self.mu.mem_write(0x1F204010, struct.pack("<I", 0x0004))
        self.mu.mem_write(0x1F006008, bytes([0x01]))
        self.mu.mem_write(0x1F000928, bytes([0x33]))

        self.mu.hook_add(UC_HOOK_MEM_READ, self._gic_read, begin=GIC_BASE, end=GIC_BASE + GIC_SIZE - 1)
        self.mu.hook_add(UC_HOOK_MEM_WRITE, self._gic_write, begin=GIC_BASE, end=GIC_BASE + GIC_SIZE - 1)
        self.mu.hook_add(UC_HOOK_MEM_READ, self._riu_read, begin=RIU_BASE, end=RIU_BASE + RIU_SIZE - 1)
        self.mu.hook_add(UC_HOOK_MEM_WRITE, self._riu_write, begin=RIU_BASE, end=RIU_BASE + RIU_SIZE - 1)
        self.mu.hook_add(UC_HOOK_CODE, self._bootm_hook, begin=0x20208000, end=0x20208003)
        for off in range(0, len(self.fw) - 3, 4):
            if self.fw[off : off + 4] == b"\x03\xf0\x20\xe3":
                pc = MBOOT_BASE + off
                self.mu.hook_add(UC_HOOK_CODE, self._wfi_hook, begin=pc, end=pc + 3)
        self.mu.hook_add(UC_HOOK_INTR, self._intr_hook)

    def queue_commands(self, cmds):
        for c in cmds:
            for ch in (c + "\r"):
                self.rx_queue.append(ord(ch))

    def queue_bytes(self, data):
        for b in data:
            self.rx_queue.append(b)

    def _inject_rx_frame(self, uc, frame):
        if self.emac_rbqp == 0:
            return
        desc_addr = self.emac_rbqp + self.emac_rx_push_idx * 8
        addr_word, _ = struct.unpack("<II", uc.mem_read(desc_addr, 8))
        buf_addr = addr_word & ~3
        uc.mem_write(buf_addr, frame)
        uc.mem_write(desc_addr, struct.pack("<II", addr_word | 1, len(frame) & 0x7FF))
        self.emac_rx_push_idx = (self.emac_rx_push_idx + 1) & 127

    def _update_i2c_gpio(self, reg_val):
        scl = 1 if (reg_val & 0x02) else (1 if (reg_val & 0x04) else 0)
        sda = 1 if (reg_val & 0x20) else (1 if (reg_val & 0x40) else 0)
        self.i2c_eeprom.update(scl, sda)
        in_bits = (0x01 if scl else 0) | (0x10 if (sda and not self.i2c_eeprom.sda_drive_low) else 0)
        self.gpio_0494 = (reg_val & ~0x11) | in_bits

    def _gic_read(self, uc, access, address, size, value, user_data):
        v = self.gic_regs.get(address, 0)
        uc.mem_write(address, struct.pack("<I", v & 0xFFFFFFFF)[:size])

    def _gic_write(self, uc, access, address, size, value, user_data):
        self.gic_writes.append((address, value))
        self.gic_regs[address] = value

    def _riu_read(self, uc, access, address, size, value, user_data):
        if address == 0x1F201328:
            if not self.rx_queue:
                if self.interactive_stdin:
                    try:
                        line = input()
                        for ch in (line + "\r"):
                            self.rx_queue.append(ord(ch))
                    except EOFError:
                        self.queue_commands(["quit"])
                else:
                    self.idle_lsr_polls += 1
                    if self.idle_lsr_polls > 20000:
                        uc.emu_stop()
            else:
                self.idle_lsr_polls = 0
            lsr = 0x60 | (0x01 if self.rx_queue else 0x00)
            uc.mem_write(address, struct.pack("<I", lsr)[:size])
        elif address == 0x1F201300:
            b = self.rx_queue.popleft() if self.rx_queue else 0
            uc.mem_write(address, struct.pack("<I", b)[:size])
        elif address == 0x1F006050:
            self.timer0_ticks += 250
            uc.mem_write(address, struct.pack("<H", self.timer0_ticks & 0xFFFF))
        elif address == 0x1F006054:
            uc.mem_write(address, struct.pack("<H", (self.timer0_ticks >> 16) & 0xFFFF))
        elif address == 0x1F006090:
            uc.mem_write(address, struct.pack("<H", self.timer1_ticks & 0xFFFF))
        elif address == 0x1F006094:
            uc.mem_write(address, struct.pack("<H", (self.timer1_ticks >> 16) & 0xFFFF))
        elif address == 0x1F000928:
            uc.mem_write(0x1F000928, bytes([self.gpio_0494]))
        elif address == 0x1F203140:
            uc.mem_write(0x1F203140, struct.pack("<H", 0x1000)[:size])
        elif address == 0x1F204068:
            uc.mem_write(0x1F204068, struct.pack("<I", self.emac_man_read_val & 0xFFFF))
        elif 0x1F222600 <= address < 0x1F222700:
            v = self.fcie.read16(address - 0x1F222600)
            uc.mem_write(address, struct.pack("<H", v)[:size])
        elif 0x1F222800 <= address < 0x1F222C00:
            v = self.fcie.read_cifd16(address - 0x1F222800)
            uc.mem_write(address, struct.pack("<H", v)[:size])

    def _riu_write(self, uc, access, address, size, value, user_data):
        if address == 0x1F201300:
            b = value & 0xFF
            self.uart_tx.append(b)
            if self.on_uart_tx:
                self.on_uart_tx(b)
            if (b == ord("C") and self.xmodem_payload is not None and
                    not self.xmodem_sent and b"loadx " in self.uart_tx[-48:]):
                self.xmodem_sent = True
                stream = build_xmodem_stream(self.xmodem_payload)
                self.rx_queue.extendleft(reversed(stream))
        elif address == 0x1F005CB8:
            self.sw_reset_val = value & 0xFF
        elif address == 0x1F000928:
            self._update_i2c_gpio(value & 0xFF)
        elif address == 0x1F203114:
            if value & 1:
                self.miu_flush_count += 1
        elif address == 0x1F201790:
            self.fcie_clk_writes.append(value & 0xFFFF)
        elif address in (0x1F203D40, 0x1F203DB8):
            self.fcie_mux_writes.add(address)
        elif 0x1F247E00 <= address < 0x1F248000:
            self.fcie_pll_writes += 1
        elif address == 0x1F005CA8:
            self.pm51_boot_key = value & 0xFFFF
        elif address == 0x1F005700:
            self.pm51_base_hi = value & 0xFFFF
        elif address in (0x1F204274, 0x1F204275, 0x1F006768, 0x1F00669D,
                         0x1F0066A1, 0x1F0066ED, 0x1F0064E4, 0x1F0067F8):
            self.ephy_writes.add(address)
        elif 0x1F006000 <= address < 0x1F006100:
            self.piu_writes.append((address, size, value))
            if address == 0x1F006000 and value == 1:
                self.wdt_kicked = True
        elif 0x1F204000 <= address < 0x1F204220:
            off = address - 0x1F204000
            self.emac_writes[off] = value
            if off == 0x00:
                self.emac_ctl = (self.emac_ctl & 0xFFFF0000) | (value & 0xFFFF)
            elif off == 0x30:
                self.emac_rbqp = (self.emac_rbqp & 0xFFFF0000) | (value & 0xFFFF)
            elif off == 0x34:
                self.emac_rbqp = (self.emac_rbqp & 0x0000FFFF) | ((value & 0xFFFF) << 16)
                self.emac_rx_push_idx = 0
            elif off == 0x18:
                self.emac_tar = (self.emac_tar & 0xFFFF0000) | (value & 0xFFFF)
            elif off == 0x1C:
                self.emac_tar = (self.emac_tar & 0x0000FFFF) | ((value & 0xFFFF) << 16)
            elif off == 0x20:
                tx_len = value & 0xFFFF
                if tx_len > 0 and self.emac_tar >= 0xA0000000:
                    phys = (self.emac_tar - 0xA0000000) & 0xFFFFFFFF
                    if (LOW_DRAM_BASE <= phys < LOW_DRAM_BASE + LOW_DRAM_SIZE or
                        HIGH_DRAM_BASE <= phys < HIGH_DRAM_BASE + HIGH_DRAM_SIZE or
                        EMAC_DRAM_BASE <= phys < EMAC_DRAM_BASE + EMAC_DRAM_SIZE):
                        frame = bytes(uc.mem_read(phys, tx_len))
                        if self.emac_ctl & 0x80:
                            self._inject_rx_frame(uc, frame)
                        else:
                            for resp in self.net_peer.handle_tx(frame):
                                self._inject_rx_frame(uc, resp)
            elif off == 0x68:
                self.emac_last_man = (self.emac_last_man & 0xFFFF0000) | (value & 0xFFFF)
            elif off == 0x6C:
                self.emac_last_man = (self.emac_last_man & 0x0000FFFF) | ((value & 0xFFFF) << 16)
                self.emac_man_cmds.append(self.emac_last_man)
                phy = (self.emac_last_man >> 23) & 0x1F
                reg = (self.emac_last_man >> 18) & 0x1F
                op = (self.emac_last_man >> 28) & 0xF
                if op == 6:
                    self.emac_man_read_val = self.phy_regs.get((phy, reg), 0)
                elif op == 5:
                    self.phy_regs[(phy, reg)] = self.emac_last_man & 0xFFFF
        elif 0x1F222600 <= address < 0x1F222700:
            self.fcie.write16(uc, address - 0x1F222600, value)
        elif 0x1F222800 <= address < 0x1F222C00:
            self.fcie.write_cifd16(address - 0x1F222800, value)

    def _bootm_hook(self, uc, address, size, user_data):
        self.bootm_trap = (
            uc.reg_read(UC_ARM_REG_R0),
            uc.reg_read(UC_ARM_REG_R1),
            uc.reg_read(UC_ARM_REG_R2),
        )
        self.bootm_cpsr = uc.reg_read(UC_ARM_REG_CPSR)
        uc.emu_stop()

    def _wfi_hook(self, uc, address, size, user_data):
        self.reached_wfi = True
        uc.emu_stop()

    def _intr_hook(self, uc, intno, user_data):
        if intno == 13:
            fid = uc.reg_read(UC_ARM_REG_R0)
            self.psci_calls.append(fid)
            if fid == 0x84000000:
                uc.reg_write(UC_ARM_REG_R0, 0x00010000)
            elif fid in (0x84000001, 0x84000002, 0x84000003):
                uc.reg_write(UC_ARM_REG_R0, 0)
            else:
                uc.reg_write(UC_ARM_REG_R0, 0xFFFFFFFF)
            return
        if intno == 2:
            uc.reg_write(UC_ARM_REG_LR, uc.reg_read(UC_ARM_REG_PC))
            uc.reg_write(UC_ARM_REG_PC, MBOOT_BASE + 0x08)
            return
        print(f"[INTR] intno={intno} pc=0x{uc.reg_read(UC_ARM_REG_PC):08x}", file=sys.stderr)
        uc.emu_stop()

    def run(self, max_insns=100000000):
        self.mu.reg_write(UC_ARM_REG_CPSR, 0x1D3)
        self.mu.emu_start(MBOOT_BASE, MBOOT_BASE + len(self.fw), count=max_insns)
