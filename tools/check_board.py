"""Reload the SRAM demo, feed the fish over VCP, check rendering and reload its UFS save."""
import argparse
from pathlib import Path
import re
import sys
import time

import serial
from serial.tools.list_ports import comports

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "stm32"))
from build import run_ram


def wait_for(port, pattern, timeout=18):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = port.readline().decode("ascii", errors="replace").strip()
        if line:
            print(line, flush=True)
            match = re.fullmatch(pattern, line)
            if match:
                return match
    raise RuntimeError(f"Timed out waiting for {pattern}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="ST-LINK virtual COM port of the board to test")
    args = parser.parse_args()
    probe = next((p.serial_number for p in comports() if p.device == args.port and p.vid == 0x0483), None)
    if not probe:
        parser.error("Expected an ST-LINK virtual COM port with a USB serial number")
    image = ROOT / "build/ram/pocket-tank.bin"
    with serial.Serial(args.port, 115200, timeout=0.3) as port:
        def reload():
            port.reset_input_buffer()
            run_ram(image, probe)

        def send(cmd, expect):
            port.write((cmd + "\n").encode())
            return wait_for(port, expect)

        reload()
        wait_for(port, r"POCKET TANK READY / UFS")
        send("PRESS", r"INPUT PRESS mode=0 fish=0 pellets=[1-8]")
        send("DOWN", r"INPUT DOWN mode=0 fish=1 pellets=\d+")
        for action in range(1, 5):
            send("UP", rf"INPUT UP mode={action} fish=1 pellets=\d+")
            send("PRESS", rf"INPUT PRESS mode={action} fish=1 pellets=\d+")
            time.sleep(4.6 if action == 1 else 2)
        send("PRESS", r"INPUT PRESS mode=4 fish=1 pellets=\d+")  # return to daylight
        send("SAVE", r"TANK SAVE VERIFIED")
        reload()
        wait_for(port, r"TANK SAVE RESTORED")
        wait_for(port, r"POCKET TANK READY / UFS")
        sample = wait_for(port, r"TANK fish=(\d+) frames=(\d+) ms=(\d+) decisions=(\d+) goal=\w+ meals=\d+")
        fish, frames, ms, decisions = map(int, sample.groups())
        if fish < 2 or decisions < 1 or frames < 1 or ms <= 0:
            raise RuntimeError("Tank did not advance")
        print(f"PASS: {fish} fish, {frames*1000/ms:.1f} displayed frames/s, UFS restore")


if __name__ == "__main__":
    main()
