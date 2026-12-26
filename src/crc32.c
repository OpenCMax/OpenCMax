/* CRC-32 of CronusMAX PLUS v1.24, 0x10cf0: reflected polynomial 0xEDB88320, initial value and final XOR 0xFFFFFFFF.
 * Used for the authentication reports of the PS4 (console_device.c) and its Bluetooth packets (bluetooth.c).
 * Checked by tests/verify_crc.mjs (original) and tests/verify_firmware.mjs (this file). */
#include <stdint.h>
#include <avr/pgmspace.h>

extern const uint32_t crc32_table[256];                                  /* flash 0x10cb, see startup.S */

uint32_t crc32(const uint8_t *data, uint16_t length) {
    uint32_t crc = 0xFFFFFFFF;
    while (length--) crc = crc >> 8 ^ pgm_read_dword(&crc32_table[(crc ^ *data++) & 0xff]);
    return ~crc;
}
