import argparse
import os
import sys
from mt5867_board_sim import MT5867BoardSim


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description="Interactive UART0 simulator for MT5867 BSP")
    ap.add_argument("--bin", default=os.path.join(root, "build", "mt5867_bsp.bin"))
    ap.add_argument("--tftp-dir", default=root)
    ap.add_argument("--boot-img", default="")
    ap.add_argument("--dtb", default="")
    args = ap.parse_args()

    def on_tx(b):
        sys.stdout.write(chr(b) if b < 128 else "?")
        sys.stdout.flush()

    sim = MT5867BoardSim(args.bin, on_uart_tx=on_tx, interactive_stdin=True)
    sim.net_peer.tftp_dir = args.tftp_dir

    if args.boot_img and os.path.isfile(args.boot_img):
        with open(args.boot_img, "rb") as f:
            sim.mu.mem_write(0x25000000, f.read(65536))
    if args.dtb and os.path.isfile(args.dtb):
        with open(args.dtb, "rb") as f:
            sim.mu.mem_write(0x25200000, f.read())

    sim.run(max_insns=0)


if __name__ == "__main__":
    main()
