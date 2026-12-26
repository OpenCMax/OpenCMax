# Script interpreter (GPC)

Scripts are compiled by Cronus Pro. The device runs byte code on a stack machine with 16-bit signed values.

- Slots: flash `0x15f00 + 4096 * (slot - 1)`, length in EEPROM `0x18 + 2 * (slot - 1)`, 0 = empty. A slot is copied to RAM
  `0x073d` when it is selected.
- Stack: 128 words at `0x05a7`. Global variables are the first words, reserved with `alloc` before `main_begin`.
- `main` runs every 10 ms, adjustable with `vm_tctrl`.
- A call needs two words on the stack: the frame of the caller with a flag for the result, and the return offset.
- `combo` blocks have no opcodes of their own; they are presumably compiled to variables and timers.
- `nop` (`0x4f`) before the main part protects a slot from being read with command `0x0d`.

All 86 opcodes are in [gpc_opcode_map.md](reference/gpc_opcode_map.md). Cells used by `get_val` and `set_val`, with the names
of a PlayStation pad:

| Cell | Meaning | Cell | Meaning |
|---:|---|---:|---|
| 0 | PS | 13-16 | up, down, left, right |
| 1 | Create / Share / SELECT | 17-20 | triangle, circle, cross, square |
| 2 | Options / START | 21-23 | acceleration |
| 3-5 | R1, R2, R3 | 24-26 | angular rate |
| 6-8 | L1, L2, L3 | 27 | touch pad button |
| 9-12 | right x, y, left x, y | 28, 29 | touch position |
