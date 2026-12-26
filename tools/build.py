"""Builds OpenCMax from the v1.24 firmware image and the additions in src/ and patches/.

usage: build.py AVR_GCC_BIN_DIR

Reads original/CronusMAX_PLUS_1.24_FW2.download. Writes to build/: the package OpenCMax_<version>.fw2 with its checksum
for flash.py --own-build, and v124.bin and v<version>.bin, the flash images the tests use. firmware/ is not touched.
"""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).parent))
from decode_fw2 import decode, encode  # noqa: E402

VERSION = 150                        # the only place: 150 = 1.50. Up to 199
NAME = f"OpenCMax_{VERSION // 100}.{VERSION % 100:02}.fw2"
HOOKS = 0x11550                      # unused end of the v1.24 image: patches/hooks.S
BOOT_COPY = 0x11600                  # up to MORE a device can hold a copy of boot loader code: left as it is
MORE = 0x11c00                       # empty flash up to the script slots: patches/code.S, src/dualsense.c, src/fixes.c
SLOTS = 0x15f00
READY = bytes.fromhex("80939c01")     # sts report_ready, r24
LDS_R24, LDS_R30 = bytes.fromhex("80919f04"), bytes.fromhex("e0911802")
LDS_R28, LDS_BT, LDS_HUB = bytes.fromhex("c0911802"), bytes.fromhex("8091fa04"), bytes.fromhex("8091381d")
# address -> (call target or 4-byte instruction of v1.24, function that is called instead)
PATCHES = {
    # a DualSense is recognised and driven as a DualShock 4
    0x83ee: (0x771e, "hook_type"), 0x8eea: (0x771e, "hook_type"), 0x845c: (LDS_R24, "hook_config"),
    0x9d9e: (LDS_R30, "hook_input_c"), 0x9d6c: (0x9bf2, "dualsense_usb_output"),
    0xca68: (LDS_R28, "hook_bt_event"), 0xbf04: (LDS_BT, "hook_bt_input"), 0xc3ce: (0xaf78, "dualsense_bt_output"),
    0xe9d4: (0x9a84, "extra_button_query"),
    # motion sensors and battery in the report for a PS4 or PS3, before it is marked as ready
    0x3812: (READY, "dualsense_report_ready"), 0x4068: (READY, "dualsense_report_ready"),
    # signatures for the PS4, search of a hub
    **{a: (0x996c, "dualsense_ps4_submit") for a in (0x4cae, 0x4cf2, 0x4d8c, 0x50b0)}, 0x5286: (0x999a, "dualsense_ps4_poll"),
    **{a: (LDS_HUB, "hook_hub") for a in (0x4c7c, 0x4cc2, 0x4d48, 0x5038, 0x5070, 0x5310)},
    0x8b0e: (bytes.fromhex("80913b1d"), "hub_next_port"),
    # light motor of all pads
    **{a: (0x43be, "light_motor") for a in (0x9c20, 0xa486, 0xa980, 0xa9ac, 0xb01c)},
    # white instead of the default blue
    0x9ca0: (0x77b4, "white_usb_queue"), 0xb098: (0x10cf0, "white_bt_crc"),
    0x1b64: (0x1b10, "white_board_leds"), 0x1ba4: (0x1b10, "white_board_leds"),
}
REPLACED = [(0x8b12, bytes.fromhex("8a95"), bytes.fromhex("41c4"))]     # after hub_next_port: rjmp 0x9396, end of the state
# functions of v1.24 the added code calls; the variables are in src/ram_map.ld
FUNCTIONS = {"usb_host_queue": 0x77b4, "usb_host_control": 0x79fa, "l2cap_send": 0xadb8, "ps4_send_output": 0x9bf2, "bt_ps4_output": 0xaf78, "rumble_scaled": 0x43be,
             "crc32": 0x10cf0, "ps4_relay_submit": 0x996c, "ps4_relay_poll": 0x999a,
             "ps4_touch_query": 0x9a84, "board_leds": 0x1b10}


def call(address):
    word = address // 2
    return bytes((0x0e | (word >> 16 & 1), 0x94)) + (word & 0xffff).to_bytes(2, "little")


def ldi24(value):
    return bytes((0x80 | value & 15, 0xe0 | value >> 4))


def assemble(bin_dir, address, *arguments):
    with tempfile.TemporaryDirectory() as tmp:
        elf, raw = Path(tmp, "h.elf"), Path(tmp, "h.bin")
        run = lambda tool, *a: subprocess.run([str(Path(bin_dir, f"avr-{tool}" + (".exe" if sys.platform == "win32" else ""))), *map(str, a)], check=True, capture_output=True, text=True).stdout
        run("gcc", "-mmcu=at90usb1286", "-nostdlib", f"-Wl,-Ttext={address:#x}", "-o", elf, *arguments)
        if any(f" {s} " in line and int(line.split()[2], 16) for s in (".data", ".bss", ".rodata") for line in run("objdump", "-h", elf).splitlines()):
            raise SystemExit("the added code must not own RAM")
        run("objcopy", "-O", "binary", "-j", ".text", elf, raw)
        symbols = {p[2]: int(p[0], 16) for p in map(str.split, run("nm", elf).splitlines()) if len(p) == 3}
        return raw.read_bytes(), symbols


def build(bin_dir):
    official = (ROOT / "original/CronusMAX_PLUS_1.24_FW2.download").read_bytes()
    key, original = decode(official)
    if encode(original, key) != official:
        raise SystemExit("the packer does not reproduce the official file")
    flag, src = f"-DFIRMWARE_VERSION={VERSION}", ROOT / "src"
    code, symbols = assemble(bin_dir, HOOKS, flag, ROOT / "patches/hooks.S")
    more, found = assemble(bin_dir, MORE, "-Os", "-std=gnu99", "-Wall", "-Werror", "-fno-jump-tables", flag,
                           *(f"-Wl,--defsym={k}={v}" for k, v in FUNCTIONS.items()), ROOT / "patches/code.S",
                           src / "fixes.c", src / "dualsense.c", src / "ram_map.ld", "-lc", "-lgcc")
    symbols |= found
    more += b"\xff" * (-len(more) % 256)
    if MORE + len(more) > SLOTS:
        raise SystemExit("the added code reaches the script slots")
    image = bytearray(original)
    if set(image[HOOKS:HOOKS + len(code)]) != {255} or HOOKS + len(code) > len(image):
        raise SystemExit("no room for the hooks")
    image[HOOKS:HOOKS + len(code)] = code
    changes = [(a, old if isinstance(old, bytes) else call(old), call(symbols[name])) for a, (old, name) in PATCHES.items()] + REPLACED
    bcd = (VERSION - 100) // 10 * 16 + VERSION % 10
    changes += [(a, ldi24(0x24 - less), ldi24(bcd - less)) for a, less in ((0xf226, 0), (0xf3a2, 0), (0xf3aa, 0x10))]
    for address, old, new in changes:
        if image[address:address + len(old)] != old:
            raise SystemExit(f"unexpected code at {address:#x}")
        image[address:address + len(old)] = new
    if len(image) != BOOT_COPY:
        raise SystemExit("unexpected length of the original image")
    image += b"\xff" * (MORE - len(image)) + more
    package = encode(image, key, skip=range(BOOT_COPY // 256, MORE // 256))
    if decode(package) != (key, bytes(image)):
        raise SystemExit("the package does not decode to the image")
    (ROOT / "build").mkdir(exist_ok=True)
    (ROOT / "build/v124.bin").write_bytes(original)
    (ROOT / f"build/v{VERSION}.bin").write_bytes(image)
    digest = hashlib.sha256(package).hexdigest()
    (ROOT / "build" / NAME).write_bytes(package)
    (ROOT / "build" / f"{NAME}.sha256").write_text(f"{digest}  {NAME}\n", encoding="ascii", newline="\n")
    print(f"build/{NAME}: {len(code)} + {len(more)} bytes added, {len(package) // 258} records, SHA-256 {digest}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    build(sys.argv[1])
