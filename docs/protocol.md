# Commands from the PC

The PC PROG port is a HID device (`2008:0001`, usage page `0xffab`) with reports of 64 bytes in both directions. A command
starts with `<code> <length low> <length high> 01`, data from byte 4. Dispatcher: `process_pc_command` (`0xf692`,
`src/pc_link.c`).

| Code | Action | Changes something |
|---|---|---|
| `01`, `02` | input, or input and output values, continuously | - |
| `03` | upload a script to RAM and run it | RAM |
| `04` | the PC plays the pad | RAM |
| `05` / `06` | read / save settings | `06`: EEPROM |
| `07`, `08`, `09` | unload the script and hold, back to the slot, unload | RAM |
| `0a`, `0b` | press the button of the device | yes |
| `0c` | turn the pad off | yes |
| `0d` | read a script slot | - |
| `e0` / `e1` | read the Bluetooth address / pair for the PS3 | `e1`: yes |
| `e2` | **erase** lengths of all scripts and script variables | EEPROM |
| `f0` | version | - |
| `f1` | device information with **serial number**, do not publish | - |
| `fa` | **locks the device**, no way back is known. Never send it | EEPROM |
| `fd` | read flash: address (4 bytes), number of bytes (1-60) | - |
| `fe` | end monitoring and hold | RAM |
| `ff` | start the boot loader | restarts |
