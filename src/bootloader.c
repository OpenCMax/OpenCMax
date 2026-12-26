/* Reconstruction of the boot loader of CronusMAX PLUS, 0x1fa00-0x20000.
 * Made from a copy of its upper 1536 bytes found in unused application flash (0x11600-0x11c00) of a device; whether the
 * device runs exactly this version is not known. The start of receive_record() and the control handler, 0x1f800-0x1fa00,
 * is missing: what is written here for it is inferred and marked. The model excludes record 0xfff0, which
 * creates the chip identity table (provision_identity).
 * Checked by tests/verify_bootloader.mjs: original code and this file write the same flash from real FW2 files.
 * A program of its own, not linked with the other files. */
#include <stdint.h>
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/wdt.h>
#include <avr/boot.h>
#include <avr/eeprom.h>

enum { RECORD_SIZE = 258, PACKET = 64, APPLICATION_END = 0x16700, MASK_LAST = 73 };

/* An FW2 file is a row of HID output reports of 258 bytes: header word and 256 bytes of data.
 *   0xffff          leave the boot loader
 *   0xfff0          create the identity table
 *   0xff00          write EEPROM: address, length, data
 *   key << 12 | n   flash page n; page 0 without a key erases the whole application first */
enum { NO_HEADER, RESTART, IDENTITY, EEPROM_BLOCK, FLASH_PAGE };

/* USB descriptors. The same 74 bytes are the mask that FW2 pages with a key are XORed with. */
uint8_t descriptors[MASK_LAST + 1] = {
    18, 1, 0x10, 0x01, 0, 0, 0, 64, 0x08, 0x25, 0x01, 0x80, 0x20, 0x01, 0, 0, 0, 1,            /* device 2508:8001, release 1.20 */
    9, 2, 34, 0, 1, 1, 0, 0xc0, 50, 9, 4, 0, 0, 1, 3, 0, 0, 0,                                 /* configuration, interface */
    9, 0x21, 0x11, 0x01, 0, 1, 0x22, 22, 0, 7, 5, 0x81, 3, 64, 0, 64,                          /* HID, endpoint 1 IN */
    0x06, 0x9c, 0xff, 0x09, 0x1c, 0xa1, 0x88, 0x75, 8, 0x15, 0, 0x26, 0xff, 0, 0x96, 0x02, 0x01, 9, 0x2d, 0x91, 2, 0xc0
};                                                                       /* report: 258 bytes out */
uint8_t mask_index;                                                      /* @0x014a, runs on from page to page */

void provision_identity(void);                                           /* not reconstructed */
uint16_t isp_read_data16(uint16_t cmd);                                  /* 0x1f910 */
void isp_write_cmd_data16(uint16_t cmd, uint16_t v);                     /* 0x1f952 */

static uint8_t unmask(uint8_t v, uint8_t step) {
    v ^= descriptors[mask_index];
    mask_index += step;
    if (mask_index > MASK_LAST) mask_index -= MASK_LAST;
    return v;
}

static void erase_page(uint32_t a) { boot_page_erase(a); boot_spm_busy_wait(); }

static uint8_t parse_header(uint16_t h, uint8_t *key, uint32_t *page) {
    uint32_t a;
    if (h == 0xffff) return RESTART;                                     /* inferred: this test is in the missing part */
    if (h == 0xfff0) return IDENTITY;
    if (h == 0xff00) return EEPROM_BLOCK;
    if (h & 8) PORTE ^= 0x80;                                            /* LED: 8 pages on, 8 pages off */
    *key = h >> 12;
    h &= 0x0fff;
    if (!h) {
        if (*key) mask_index = *key - 1;
        else for (a = 0; a < APPLICATION_END; a += SPM_PAGESIZE) erase_page(a);
    }
    *page = (uint32_t)h << 8;
    erase_page(*page);
    return FLASH_PAGE;
}

void receive_record(void) {                                              /* SET_REPORT of the control endpoint */
    uint8_t block[256], *dst = block, kind = NO_HEADER, key = 0, offset = 0, n, count;
    uint16_t left = RECORD_SIZE;
    uint32_t page = 0;
    do {                                                                 /* inferred from the register use: packet loop */
        while (!(UEINTX & 1 << RXOUTI));
        count = left > PACKET ? PACKET : left;
        for (n = count; n; n -= 2) {
            uint8_t first = UEDATX, second = UEDATX;
            if (kind == NO_HEADER) kind = parse_header(first | second << 8, &key, &page);
            else if (kind == EEPROM_BLOCK) { *dst++ = first; *dst++ = second; }
            else if (kind == FLASH_PAGE) {
                uint16_t word = first | second << 8;
                if (key) {                                               /* masked pages have the high byte first */
                    word = unmask(first, key) << 8;
                    word |= unmask(second, key - 1);
                }
                boot_page_fill(page + offset, word);
                offset += 2;
            }
        }
        left -= count;
        UEINTX = (uint8_t)~(1 << RXOUTI);
    } while (left);
    while (!(UEINTX & 1 << TXINI));
    UEINTX = (uint8_t)~(1 << TXINI);
    switch (kind) {
    case RESTART:
        UDCON |= 1;                                                      /* off the bus, then a reset by the watchdog */
        wdt_enable(WDTO_250MS);
        for (;;);
    case IDENTITY: provision_identity(); break;
    case EEPROM_BLOCK:
        eeprom_write_block(block + 4, (void *)(block[0] | block[1] << 8), block[2] | block[3] << 8);
        eeprom_busy_wait();
        break;
    case FLASH_PAGE: boot_page_write(page); boot_spm_busy_wait(); break;
    }
}

static void send_descriptor(const uint8_t *p, uint8_t size, uint8_t wanted) {
    uint8_t n;
    if (size > wanted) size = wanted;
    do {
        while (!(UEINTX & 1 << TXINI));
        n = size > PACKET ? PACKET : size;
        size -= n;
        while (n--) UEDATX = *p++;
        UEINTX = (uint8_t)~(1 << TXINI);
    } while (size);
}

static void control_request(void) {                                      /* 0x1f990 */
    uint8_t type = UEDATX, request = UEDATX, value = UEDATX, value_high = UEDATX, length;
    (void)UEDATX; (void)UEDATX;
    length = UEDATX;
    (void)UEDATX;
    UEINTX = (uint8_t)~(1 << RXSTPI | 1 << RXOUTI | 1 << TXINI);         /* inferred up to here: the order of the tests, too */
    if (type == 0x21 && request == 9) { receive_record(); return; }
    if (type & 0x80) {
        if (request == 6) switch (value_high) {
        case 1: send_descriptor(descriptors, 18, length); return;
        case 2: send_descriptor(descriptors + 18, 34, length); return;
        case 0x22: send_descriptor(descriptors + 52, 22, length); return;
        }
    } else if (request == 5) {
        UEINTX = (uint8_t)~(1 << TXINI);
        while (!(UEINTX & 1 << TXINI));
        UDADDR = value | 1 << ADDEN;
        return;
    } else if (request == 9) { UEINTX = (uint8_t)~(1 << TXINI); return; }
    UECONX = 1 << STALLRQ | 1 << EPEN;
}

void boot_main(void) {                                                   /* 0x1fdec */
    uint8_t released = 0;
    uint16_t i;
    cli();
    MCUSR = 0;
    wdt_disable();
    UDCON = 1;
    UDIEN = 0;
    USBCON = 1 << FRZCLK;
    DDRF = DDRE = DDRD = DDRC = DDRB = DDRA = 0;
    TIMSK3 = TIMSK2 = TIMSK1 = TIMSK0 = 0;
    ADCSRA = 0;
    for (i = 1000; i; i--) __builtin_avr_delay_cycles(1600);             /* 100 ms */
    DDRD = 0x09;
    DDRE = 0x83;
    PORTD &= 0xf6;
    PORTE |= 0x03;
    DDRF = 0xff;
    PORTF = 0x0c;                                                        /* a sign on the display */
    if (isp_read_data16(0x08b5) >> 8 != 0x61) for (;;);                  /* no ISP1161 */
    PORTF |= 1;
    PORTE |= 0x80;
    isp_write_cmd_data16(0x08ba, 0x3240);
    UHWCON = 0x81;
    USBCON = 1 << USBE | 1 << FRZCLK;
    PLLCSR = 0x16;
    while (!(PLLCSR & 1 << PLOCK));
    USBCON = 1 << USBE | 1 << OTGPADE;
    UDCON = 0;
    UENUM = 0;
    PORTF = 0x19;                                                        /* another sign: waits for the PC */
    for (;;) {                                                           /* no interrupts, everything is polled */
        if (UEINTX & 1 << RXSTPI) control_request();
        else if (UDINT & 1 << EORSTI) {
            UECONX = 1 << EPEN;
            UECFG0X = 0;
            UECFG1X = 0x32;                                              /* endpoint 0, 64 bytes */
            UDINT = 0;
        }
        if (PINE & 1 << 6) released = 1;                                 /* a new press of the button leaves the loader */
        else if (released) break;
    }
    UDCON |= 1;
    wdt_enable(WDTO_250MS);
    for (;;);
}
