# Pads and consoles

## Wired pads

The type comes from a VID/PID list in flash (`0x14cc`), otherwise from the interface class.

| Pad | Recognised by | Type at `0x04f9` |
|---|---|---|
| DualShock 3 and compatible | `054c:0268`, `054c:042f` | 2 |
| Xbox 360 | class `ff/5d/01` | 3 |
| Xbox 360 wireless receiver | class `ff/5d/81` | 4 |
| Bluetooth dongle | class `e0/01/01` | 5 |
| other HID pads | class `03/00/00`, report descriptor is parsed | 6 |
| DualShock 4 and licensed pads | `054c:05c4`, `054c:09cc`, `054c:06c4`, `0f0d:0055`, `0f0d:0066`, `146b:0d01`, `1532:1000` | 7 |
| **DualSense, DualSense Edge** | `054c:0ce6`, `054c:0df2`, OpenCMax | 7 |
| Xbox One | class `ff/47/d0` | 8 |

## DualSense

It takes the way of a DualShock 4. `dualsense_to_ds4()` rearranges each input report on arrival, so everything behind it
works unchanged.

| Field, offset from the report number | DualShock 4 | DualSense |
|---|---:|---:|
| sticks | 1-4 | 1-4 |
| direction and face buttons, shoulder buttons | 5, 6 | 8, 9 |
| PS, touch pad button | 7 | 10 |
| L2, R2 | 8, 9 | 5, 6 |
| time stamp of the sensors | 10 (16 bit, 16/3 us) | 28 (32 bit, 1/3 us) |
| angular rates, accelerations | 13, 19 | 16, 22 |
| battery | 30 | 53 |
| touch | 33 number of packets, 34 time, 35 points | 33 points, 41 time |

The touch pad has 1920 x 1080 points instead of 1920 x 942, so y is scaled.

**Output:** report `0x02` on USB, `0x31` with sequence number and CRC-32 on Bluetooth. Over Bluetooth the pad first has to
be told to end its own light animation. Reading feature report 9 switches it to full reports.

**DualSense Edge:** byte 10 also has left Fn `0x10`, right Fn `0x20`, left back `0x40`, right back `0x80`. These appear
only in the default profile (Fn + triangle). With another profile the pad sends the assigned button instead. Bytes 51-52
repeat direction, face buttons, Create, Options and PS as they are physically pressed.

## Bluetooth

A dongle is driven by the firmware itself: HCI (`0xc532`), L2CAP and HID (`0xb4b6`). With EEPROM `0x38` set it searches for
pads. The type is taken from the name.

| Name | Type at `0x04fa` | PIN |
|---|---|---|
| `PLAYSTA...`, `Navigat...` | 1 DualShock 3 | - |
| `Nintendo...` | 2 Wii Remote, 4 Wii U Pro | by address |
| `Wireless Controller` | 5 DualShock 4 | `0000` |
| `DualSense Wireless Controller`, `DualSense Edge Wireless Controller` | 5, OpenCMax | `0000` |

All DualSense names were confirmed by connecting real pads.

## Consoles

The console type is recognised from the length of its configuration request, or set in the settings.

| Console | Device shown | Output packet that is understood |
|---|---|---|
| PS3 | `054c:0268` | 49 bytes, light motor only on or off, LED mask |
| Xbox 360 | `045e:028e` | LED and rumble commands |
| PS4 | `054c:05c5` | report 5: rumble, RGB |
| Xbox One | `045e:02d1` | rumble with trigger motors, power, authentication |

**Motion for the PS3.** v1.24 sends two of three axes with the wrong sign and no angular rate. OpenCMax sends
`x = 512 + ax`, `y = 512 - az`, `z = 512 - ay` with 113 units for 1 g, and `512 - rate / 12`.

**Light motor.** A PS3 sends 1 for "on". v1.24 passed the 1 on as a strength of 1 of 255; OpenCMax makes it full strength.

## Authentication on the PS4

OpenCMax forwards PS4 authentication requests F0-F3 to a connected PS4 controller and returns its responses to the console.

- With a direct connection, the PS4 controller handles both authentication and gameplay.
- With a USB hub, the controller at address `0x11` handles authentication while the other controller provides gameplay input.

v1.24 gives address `0x11` to the first device it finds, searching from the last port to the first, and starts over for
ever if there is only one. OpenCMax (`hub_next_port` in `src/fixes.c`) switches off a DualSense or Bluetooth dongle that is
found first, looks for the pad that can sign, and comes back to the other one. After four rounds it uses a single device.

Host states (`0x012e`): `0x05-0x0a` enumeration, `0x0b` running, `0x10-0x14` hub start, `0x15-0x22` port search, `0x23`
address for the signing pad, `0x26-0x29` request to it, `0x2a-0x2e` switch to the second device on Xbox consoles.
