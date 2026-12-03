"""Build Pocket Tank for the NUCLEO-F413ZH. Optional ST-LINK trial runs in SRAM."""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import re
import struct
import subprocess

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
BSP = PROJECT / "bsp"
PKGS = Path(os.environ.get("PLATFORMIO_PACKAGES_DIR", Path.home() / ".platformio/packages"))


def build(target):
    out = PROJECT / "build" / target
    out.mkdir(parents=True, exist_ok=True)
    pico = PKGS / "framework-arduinopico"
    cmsis = Path(os.environ.get("STM32_CMSIS_DIR", pico / "pico-sdk/lib/btstack/port/stm32-f4discovery-usb/Drivers/CMSIS"))
    rtos = Path(os.environ.get("FREERTOS_DIR", pico / "FreeRTOS-Kernel"))
    gcc = str(Path(os.environ.get("ARM_GCC_BIN", PKGS / "toolchain-gccarmnoneeabi/bin")) / "arm-none-eabi-")
    device = cmsis / "Device/ST/STM32F4xx"
    port = rtos / "portable/GCC/ARM_CM4F"
    includes = [HERE, PROJECT / "upstream", out, BSP, rtos / "include", port, cmsis / "Core/Include", device / "Include"]
    flags = ["-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard", "-Os",
             "-std=gnu11", "-g", "-ffunction-sections", "-fdata-sections", "-DSTM32F413xx",
             "-DVOICE_XIAOZHI"]  # shared board profile with reference clock and selectable USART6 rate
    # The shared modem translation unit also implements TLS. Only its UFS and AT sections are linked.
    ca = (BSP / "xiaozhi/tenclass-root.pem").read_text(encoding="ascii")
    (out / "root_ca.h").write_text("static const char root_ca[] = " + json.dumps(ca) + ";\n", encoding="ascii")
    sources = [*HERE.glob("*.c"), PROJECT / "upstream/tank.c", PROJECT / "upstream/progression.c",
               BSP / "board.c", BSP / "display.c", BSP / "modem.c",
               device / "Source/Templates/gcc/startup_stm32f413xx.s", rtos / "tasks.c", rtos / "list.c",
               port / "port.c", rtos / "portable/MemMang/heap_4.c"]

    def compile_one(src):
        obj = out / (src.stem + ".o")
        extra = []
        if src == BSP / "display.c":
            extra = ["-DVOICE_WAKE", "-DVOICE_OFFICIAL_LCD"]
        if src == BSP / "modem.c":
            extra = ["-DVOICE_SENSORS"]
        if src.parent == HERE:
            extra += ["-Wall", "-Wextra", "-Werror"]
        subprocess.run([gcc + "gcc", *flags, *extra, *["-I" + str(p) for p in includes],
                        "-c", src, "-o", obj], check=True)
        return obj

    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        objects = list(pool.map(compile_one, sources))
    layout = BSP / "xiaozhi/ram.ld"
    symbols = []
    if target == "flash":
        layout = BSP / "voice.ld"
        symbols = ["-Wl,--defsym," + k + "=" + hex(v) for k, v in
                   {"APP_VECT": 0x08000000, "APP_CODE": 0x08004000, "APP_CODE_SIZE": 0x17c000,
                    "APP_DATA": 0x20000000, "APP_DATA_SIZE": 0x50000}.items()]
    elf = out / "pocket-tank.elf"
    subprocess.run([gcc + "gcc", *flags, *objects, "-T", layout, *symbols, "-nostartfiles", "--specs=nano.specs",
                    "--specs=nosys.specs", "-Wl,--gc-sections", "-Wl,-Map=" + str(out / "tank.map"),
                    "-lm", "-o", elf], check=True)
    subprocess.run([gcc + "size", elf], check=True)
    image = elf.with_suffix(".bin")
    subprocess.run([gcc + "objcopy", "-O", "binary", elf, image], check=True)
    return image


def run_ram(image, probe):
    if not re.fullmatch(r"[0-9A-Fa-f]+", probe):
        raise SystemExit("Expected the ST-LINK USB serial number in hexadecimal")
    ram, top = 0x20000000, 0x20050000
    data = image.read_bytes()
    sp, reset = struct.unpack_from("<II", data)
    if not (sp == top and 8 < len(data) < top - ram and reset & 1 and ram < reset < ram + len(data)):
        raise SystemExit("Invalid F413 SRAM image")
    ocd = Path(os.environ.get("OPENOCD_DIR", PKGS / "tool-openocd"))
    cmds = ["adapter serial " + probe, "gdb_port disabled", "tcl_port disabled", "telnet_port disabled",
            "init", "if {([mrw 0xe0042000] & 0xfff) != 0x463} {error {Expected STM32F413/423}}",
            "reset halt", "load_image pocket-tank.bin 0x20000000 bin",
            "verify_image pocket-tank.bin 0x20000000 bin", "reg msp " + hex(sp),
            "resume " + hex(reset & ~1), "shutdown"]
    subprocess.run([str(ocd / "bin/openocd"), "-s", str(ocd / "openocd/scripts"), "-c", "set WORKAREASIZE 0",
                    "-f", "board/st_nucleo_f4.cfg", *[s for c in cmds for s in ("-c", c)]],
                   check=True, cwd=image.parent)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=["ram", "flash"], default="ram")
    parser.add_argument("--run", metavar="STLINK_SERIAL", help="load the SRAM image on the specified probe")
    args = parser.parse_args()
    if args.run and args.target != "ram":
        parser.error("--run supports only --target ram")
    image = build(args.target)
    print(image, flush=True)
    if args.run:
        run_ram(image, args.run)
