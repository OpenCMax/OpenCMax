# Firmware packages (FW2) and update

A package is a row of records of 258 bytes, each sent as one HID output report to the boot loader.

| Bytes | Content |
|---|---|
| 0-1 | little endian: bits 0-11 flash page, bits 12-15 key |
| 2-257 | the 256 bytes of the page |

Records 0-255 (flash `0x00000-0x0ffff`) have a key, the same in the whole package. From record 256 on the key is 0 and the
page is stored as it is.

Pages with key *k*: 16-bit words have the high byte first and are XORed with a table of 74 bytes, the USB descriptors of
the boot loader. The position in the table starts at *k* - 1 and moves on by *k* and *k* - 1 alternately; past the end
73 is subtracted. It is not reset between pages. Packages for the same firmware version can use different keys
and still decode to the same image. See `tools/decode_fw2.py` and `receive_record` in `src/bootloader.c`.

There is no signature. v1.24 calculates a CRC-16 of itself but discards the result.

## Update

1. The normal device `2008:0001` gets `ff 00 00 01` (64 bytes) and restarts as the boot loader `2508:8001`.
2. Every record is sent with HID SET_REPORT, 10 ms apart.
3. `ff ff` and 256 zero bytes end the update; the device restarts.
4. `f0 00 00 01` asks for the version: `f0 04 00 01 50 00 01` is 1.50.

The boot loader writes the pages it is given and nothing else, so scripts, settings and pages that are not in the package
are kept.
