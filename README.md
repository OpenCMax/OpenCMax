# OpenCMax

OpenCMax is a community project that keeps the **CronusMAX PLUS** controller adapter compatible with newer controllers.
Version 1.50 builds on firmware v1.24 and adds support for DualSense and DualSense Edge on PS3 and PS4.
The update preserves your scripts and settings.

## What is new compared with v1.24

- **DualSense and DualSense Edge** work over USB and Bluetooth, including buttons, sticks, triggers, rumble,
  motion sensors, touch pad and light bar.
- **PS4** supports DualSense with a DualShock 4 connected to the same USB hub.
- **PS3** now reports tilt (SIXAXIS) correctly for DualSense and DualShock 4. The smaller rumble motor also runs
  at full strength on DualSense, DualShock 4 and Xbox controllers.
- **USB hubs** handle different port layouts, slower devices, single controllers and disconnections more reliably.
- **Battery reporting** is more accurate for DualSense and DualShock 4.
- **The default light is white** to indicate that OpenCMax is running. Scripts and consoles can still set the colour.

## Install (Windows)

OpenCMax is for the **CronusMAX PLUS** only. Hardware tests used one CM+ V1.0B board (AT90USB1286 + ISP1161A1).
Cronus Zen and other models are incompatible. Installation requires Python 3.9 or later.

1. Download this repository (Code > Download ZIP) and unpack it.
2. Connect the **PC PROG** port of the CronusMAX PLUS to the PC and close Cronus Pro.
3. Check, then install:

```
python flash.py
python flash.py --write
```

The first command checks the file and previews the update. The second installs it and verifies the firmware version.
Keep the device connected until verification finishes. Recovery after an interrupted update is untested.

To restore **v1.24**, run `python flash.py original/CronusMAX_PLUS_1.24_FW2.download --write`.

## Connecting

**PS3, DualSense by cable:** plug the pad into the CronusMAX and the CronusMAX into the console.

**PS4** requires a DualShock 4 to stay connected for authentication while you play with the DualSense.

1. Plug a USB hub into the CronusMAX.
2. Connect the DualShock 4 with a USB data cable and plug the DualSense into the same hub.
3. Plug the CronusMAX into the PS4 last, wait about 15 seconds, then press PS on the **DualSense**.

**Bluetooth:** use a USB Bluetooth dongle (a CSR8510 was used for testing) instead of the DualSense cable. Hold
**Create + PS** on the pad until its light bar blinks quickly.

| DualSense | PS3 |
|---|---|
| Options | START |
| Create | SELECT |

**DualSense Edge:** back buttons work as assigned in the pad's own profile. In the default profile they do nothing by
themselves.

**PS5 consoles are not supported.**

## Compatibility and testing

| Platform | Feature | Status |
|---|---|---|
| PS3 | DualSense and DualShock 4 over USB and Bluetooth, including rumble and motion | Works |
| PS3 | Xbox controller weak motor fix | Emulator only |
| PS4 | DualSense via USB hub with DualShock 4, including touch, rumble, motion and Bluetooth | Works |
| PS4 | Different hub port layouts and DualSense reconnection | Works |
| PS4 | DualShock 4 alone, directly or via USB hub | Works |
| PS TV | Buttons | Works |
| PS TV | DualShock 4 battery level over Bluetooth | Works |
| PS TV | Touch pad | [Unsupported](docs/development.md#known-limits) |
| General | DualSense Edge over USB and Bluetooth | Works |
| General | DualSense with a GPC script from a slot | Emulator only |

When reporting issues, include your console, controller, connection type and light colour.

## Development

See [docs/development.md](docs/development.md) for building and testing, and [docs/](docs/) for how the device works.

```
npm install
python tests/run_all.py path/to/avr-gcc/bin
```

The second command builds the firmware into `build/` and tests it, see also
[versions](docs/development.md#versions-and-releases).

| Folder | Content |
|---|---|
| `firmware/` | OpenCMax, ready to install |
| `original/` | v1.24 package for building OpenCMax and restoring the previous firmware |
| `src/` | C reference implementation of v1.24 and the OpenCMax additions in `dualsense.c` and `fixes.c` |
| `patches/` | small assembly hooks that connect the new code to v1.24 |
| `tools/` | build, package format, reading a device, recording a pad |
| `tests/` | run original and C code side by side in an AVR emulator |
| `docs/` | hardware, memory map, package format, protocols, script interpreter |

## Licence

The [MIT licence](LICENSE) covers the OpenCMax code, tools, tests and documentation.
See [NOTICE.md](NOTICE.md) for details about the firmware base and third-party components.
