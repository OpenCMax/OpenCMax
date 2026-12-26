# Development

## How the build works

`tools/build.py` builds OpenCMax from the v1.24 firmware package in four steps.

1. Decode `original/CronusMAX_PLUS_1.24_FW2.download` into a flash image.
2. Compile `src/dualsense.c`, `src/fixes.c` and `patches/*.S` into unused flash space.
3. Check each instruction listed in `PATCHES` before redirecting the call to its new function.
4. Save `build/OpenCMax_<version>.fw2` and the matching `.sha256` file.

`firmware/` holds the published version and is only changed for a release.

## C reference model

The tests build a second program from the C reference model in `src/` and the same `dualsense.c` and `fixes.c`
used in the release. The emulator compares this program with the firmware image and reports the first difference.
Keep changes under `FIRMWARE_VERSION >= 150` in the model in sync with the corresponding hooks in the image.

The installed firmware retains the v1.24 routines for chip and fuse checks, firmware checksum and session setup.
These routines are outside the scope of the C model, so it cannot be linked as standalone firmware.

## Requirements

- Python 3.9+
- avr-gcc with avr-libc for the AT90USB1286. Version 7.3.0 from the Arduino IDE package is known to work; another
  compiler version gives a different but valid package
- For the tests: Node.js 18+ and `npm install`, which gets the emulator avr8js
- Windows only for `flash.py`, `tools/read_device.py` and `tools/capture_pad.py`

## Making a change

1. Edit `src/dualsense.c` or `src/fixes.c`. They must not own RAM: only the variables of `src/ram_map.ld` exist. Constant
   tables would need `PROGMEM` with far reads, as the code lies above 64 KB.
2. For a new place in the original add an entry to `PATCHES`. Calls can be replaced directly, other places need a
   4-byte instruction and a small hook in `patches/code.S`.
3. Make the same change in the matching file of `src/` with `#if FIRMWARE_VERSION >= 150`.
4. Run `tests/run_all.py`. It builds first, so it never tests an old image.
5. Install with `python flash.py build/OpenCMax_1.50.fw2 --own-build --write`. This checks that the package is the complete
   file that was built and covers exactly the firmware area, not that it works. Without the flag only the published
   packages are accepted. If you move the package, move its `.sha256` file with it.

## Versions and releases

`VERSION` in `tools/build.py` is the only place for the version of the sources; conditions with `FIRMWARE_VERSION >= 150`
stay as they are. Raise it after every release, so that two different builds never have the same number. To release a
version, test it on a device, copy the package to `firmware/`, and in `flash.py` add its SHA-256 to `SUPPORTED_PACKAGES`
and change `PACKAGE_NAME`.

| Version | State | Changes |
|---|---|---|
| 1.50 | published | first version of OpenCMax |

Free space: about 14 KB of flash from the end of the added code to `0x15f00`; about 100 bytes at `0x11550`.

## Safety rules

- Never write to `0x15f00` and above: scripts, the identity table at `0x1ef00` and the boot loader. `flash.py` refuses it.
- Never send command `0xfa` to a device: it **locks** it (see [protocol.md](protocol.md)).
- Do not publish the reply to command `0xf1` (serial number) or a flash copy (your scripts).
- Make a copy before experiments: `python tools/read_device.py --flash 0 0x1ef00 backup.bin`

## Tests

| Test | Checks |
|---|---|
| `verify_firmware.mjs` | image and C program from reset on, with random pads, hubs, consoles and PC commands; RAM, EEPROM and bus traffic after every pass of the main loop. With a scene, a hub on a PS4 |
| `verify_dualsense.mjs` | reports recorded from a real DualSense become the right console reports; rumble, colours, touch, motion |
| `verify_<module>.mjs` | single functions of the C code against the original with random input |
| `verify_updater.py` | `flash.py` accepts only published packages and complete own builds |
| `verify_bootloader.mjs` | boot loader; needs a copy of a device (`--dump`) |

Comparisons with the C model exercised 91.9% of the v1.24 application instructions. Most of the remaining instructions
belong to routines outside the model. The models of hub, Bluetooth dongle and pads were written from specifications and open
drivers, with descriptors recorded from real devices in `tests/data`.

To add a pad, record it with `python tools/capture_pad.py VID PID SECONDS FILE`; it only reads.

## Known limits

Errors of v1.24 that are still there, because scripts may rely on them or because they are harmless in practice:

- `pow(x, 0)` gives 0 in scripts
- reading slot 9 with command `0x0d` returns data from the wrong address
- command `0x03` does not check the length of an uploaded script
- an invalid Bluetooth rumble setting changes the console type setting
- a truncated HID report descriptor is read past its end
- the power saving modes for Bluetooth rumble treat the DualShock 4 imprecisely

Limits of OpenCMax:

- no touch pad on a PS TV. It takes the CronusMAX as a DualShock 3, which has none. Shown a DualShock 4 (`054c:05c4`, with
  answers to the feature reports A3, 02 and 12) it only registers the pad (reports 13 and 14) and answers every press with
  report 14 again, which asks the pad to connect by Bluetooth; input by cable is not used. It ignores `05c5`, `0ba0` and
  `0cda`, and treats `09cc` like `05c4`. Recorded on a PS TV
- the hub is only searched after it is plugged in; plug everything into it first
- the angular rate for the PS3 has no per-pad calibration
- scripts can read the extra buttons with `ps4_touchpad(n)`: 4 left and 5 right back button, 6 left and 7 right Fn,
  8 microphone, 100 = pressed. The interpreter supports it; whether the Cronus Pro compiler accepts these numbers is
  untested
