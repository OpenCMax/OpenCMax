# Hardware and firmware structure

Addresses are byte addresses of firmware v1.24. OpenCMax keeps all of them.

## Hardware

- **U1 AT90USB1286**: 8-bit AVR, 128 KB flash, 8 KB SRAM (`0x0100-0x20ff`), 4 KB EEPROM. Its USB port is PC PROG.
- **U2 ISP1161A1**: USB host for the pad (INPUT) and USB device for the console (OUTPUT).

U2 is connected to GPIO: data D0-7 on PORTA, D8-15 on PORTC, address and chip select on PORTD, write strobe PE0, read
strobe PE1. The RGB light is on PE3 (red), PE4 (green) and PE5 (blue).

## Flash

| Range | Content |
|---|---|
| `0x00000-0x00098` | interrupt vectors |
| `0x00098-0x01524` | tables: USB descriptors, fixed packets, VID/PID list, animations |
| `0x01524-0x11550` | code of v1.24 |
| `0x11550-0x11600` | OpenCMax: `patches/hooks.S` |
| `0x11600-0x11c00` | a copy of boot loader code found in the device that was examined; left as it is |
| `0x11c00-0x15f00` | OpenCMax: `patches/code.S`, `dualsense.c`, `fixes.c`, then free |
| `0x15f00-0x1ef00` | nine script slots of 4 KB |
| `0x1ef00-0x1f000` | identity table of the device, never read or written here |
| `0x1f800-0x20000` | boot loader |

Interrupts: INT1 USB host, INT2 console side, INT6 button, USB_GEN and USB_COM for the PC, TIMER3_COMPA animations.

## Main loop

`firmware_main` (`0x1bc0`, `src/main.c`) repeats every 10 ms:

1. `read_controller` (`0x55f8`): report of the pad to 30 cells
2. `gpc_runtime_step` (`0xd3ba`): one pass of the script
3. `build_console_report` (`0x3254`): cells to the report of the console

All pads are translated to the same cells, so any pad works with any console. Maps:
[controller_pipeline_map.md](reference/controller_pipeline_map.md). Enumeration, Bluetooth and console requests run in
interrupts.

| File | Content |
|---|---|
| `main.c` | start, main loop, status display |
| `controller_io.c`, `controller_pipeline.c`, `controller_feedback.c` | pad input, console reports, rumble and lights |
| `usb_host.c`, `hid_descriptor.c` | pad side: enumeration, hub, wired pads |
| `bluetooth.c` | HCI, L2CAP and HID through a dongle |
| `console_device.c` | console side: descriptors, requests, authentication relay |
| `gpc_vm.c` | script interpreter |
| `pc_link.c`, `third_party/usb_rawhid.c` | commands from the PC |
| `settings.c`, `device_state.c`, `user_interface.c`, `isp1161_bus.c`, `crc32.c` | EEPROM, state, button and display, bus |
| `dualsense.c`, `fixes.c` | **OpenCMax** |
| `bootloader.c` | boot loader, a separate program; its first 512 bytes are missing and partly derived |
| `startup.S`, `ram_map.ld` | vectors, all RAM addresses |

## Important variables

| Address | Meaning |
|---|---|
| `0x012e` | state of the USB host, `0x0b` = pad running |
| `0x0142` | active script slot |
| `0x0158` | console: 1 PS3, 2 Xbox 360, 3 PS4, 4 Xbox One |
| `0x0159` | link to the console, 4 = running |
| `0x015b` | report for the console |
| `0x01e2` | feedback block: turn off, 4 LEDs from the console, script override, 4 LEDs in effect, changed, rumble blocked, 4 motors, changed, scale in percent |
| `0x0499` | pointer to the current report of the pad |
| `0x04f9`, `0x04fa` | type of the wired and of the wireless pad |
| `0x05a7`, `0x06a7`, `0x073d` | script stack, cells, byte code |
| `0x1d38` | hub |

A cell has 4 bytes: value now (-100 to 100), value before, time of the last press. One tick is 64.4 us.

## EEPROM

| Address | Setting |
|---|---|
| `0x18` | length of the nine scripts |
| `0x30` | console type |
| `0x38` | Bluetooth search at start |
| `0x40` | cell that acts as the device button together with PS/Guide |
| `0x48`, `0x49` | automatic PS3 pairing, Bluetooth address |
| `0x50`, `0x51` | remember slot, last slot |
| `0x58` | Bluetooth rumble mode |
| `0x60` | lock |
| `0x68` | options |
| `0x70`, `0x71` | light mode and brightness |
| `0x78` | PS4 reconnection |
| `0x80` | idle minutes until the pad is turned off |
| `0x100` | 176 words of script variables |
| `0x260` | records of the slots, 60 bytes each |
