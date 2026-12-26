/* Reconstruction of the ISP1161A1 bus driver of CronusMAX PLUS v1.24 (0x2048-0x2394).
 * D0-7 = PORTA, D8-15 = PORTC, A0 = PD0 (command), A1 = PD3 (device controller), /WR = PE0, /RD = PE1.
 * A command is 16 bits: bit 11 (0x08 in the high byte) lands on PD3 and selects the device controller.
 * Checked by tests/verify_console_device.mjs: same port writes in the same order. */
#include <stdint.h>
#include <avr/io.h>

#define DEVICE_SIDE 0x08

static void address(uint8_t lines) { PORTD = (PORTD & 0xf6) | lines; }

static void put(uint8_t lo, uint8_t hi) {
    PORTA = lo;
    PORTC = hi;
    PORTE &= ~1;
    __asm__ volatile("nop");
    PORTE |= 1;
}

static void get(uint8_t *p) {
    PORTE &= ~2;
    __asm__ volatile("nop");
    p[0] = PINA;
    p[1] = PINC;
    PORTE |= 2;
}

static void bus_input(void) { DDRA = 0; DDRC = 0; }

void isp_write_cmd(uint16_t cmd) {                                       /* 0x2048 */
    DDRA = 0xff;
    DDRC = 0xff;
    address(cmd >> 8 | 1);
    put(cmd, cmd >> 8);
}

uint16_t isp_read_data16(uint16_t cmd) {                                 /* 0x2080 */
    uint8_t v[2];
    isp_write_cmd(cmd);
    bus_input();
    address(cmd >> 8);
    get(v);
    return v[0] | v[1] << 8;
}

uint32_t isp_read_data32(uint16_t cmd) {                                 /* 0x20c2 */
    uint8_t v[2];
    uint16_t lo = isp_read_data16(cmd);
    get(v);
    return lo | (uint32_t)(v[0] | v[1] << 8) << 16;
}

void isp_write_cmd_data16(uint16_t cmd, uint16_t v) {                    /* 0x2102 */
    isp_write_cmd(cmd);
    address(cmd >> 8);
    put(v, v >> 8);
}

void isp_write_cmd_data32(uint16_t cmd, uint16_t hi, uint16_t lo) {      /* 0x219c */
    isp_write_cmd_data16(cmd, lo);
    put(hi, hi >> 8);
}

/* Endpoint n: 0 control OUT, 1 control IN, 2.. = endpoint 1.. FIFO. Data is preceded by a length word. */
uint8_t isp_ep_read(uint8_t n, uint8_t *dst) {                           /* 0x21d4 */
    uint8_t len[2], words;
    isp_write_cmd(0x810 + n);                /* read buffer */
    bus_input();
    address(DEVICE_SIDE);
    get(len);
    for (words = (len[0] + 1) >> 1; words; words--, dst += 2) get(dst);
    isp_write_cmd(0x870 + n);                /* clear buffer */
    return len[0];
}

void isp_ep_write(uint8_t n, const uint8_t *src, uint16_t len) {         /* 0x2266 */
    uint8_t words;
    isp_write_cmd(0x800 + n);                /* write buffer */
    address(DEVICE_SIDE);
    put(len, len >> 8);
    if (len)
        for (words = ((uint8_t)len + 1) >> 1; words; words--, src += 2) put(src[0], src[1]);
    isp_write_cmd(0x860 + n);                /* validate buffer */
}

/* Host controller: transfer count goes to HcTransferCounter, data through the ATL FIFO. */
void isp_read_block(uint8_t *dst, uint8_t len) {                         /* 0x22f0 */
    uint8_t words;
    isp_write_cmd_data16(0xa2, len);
    isp_write_cmd(0x41);
    bus_input();
    address(0);
    for (words = (len + 1) >> 1; words; words--, dst += 2) get(dst);
}

void isp_write_block(const uint8_t *src, uint8_t len) {                  /* 0x2344 */
    uint8_t words;
    isp_write_cmd_data16(0xa2, len);
    isp_write_cmd(0xc1);
    address(0);
    for (words = (len + 1) >> 1; words; words--, src += 2) put(src[0], src[1]);
}
