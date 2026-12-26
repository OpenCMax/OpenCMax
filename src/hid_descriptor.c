/* Reconstruction of the HID report descriptor parser of CronusMAX PLUS v1.24 (0x1594).
 * Finds where buttons and axes of a generic controller are in its input report.
 * Checked by tests/verify_usb_host.mjs against the original machine code. */
#include <stdint.h>
#include <string.h>

/* Field numbers: 0 PS/guide, 1 back, 2 start, 3 R1, 4 R2, 5 R3, 6 L1, 7 L2, 8 L3, 9 RX, 10 RY, 11 LX, 12 LY,
 * 13 up, 14 down, 15 left, 16 right, 17 triangle, 18 circle, 19 cross, 20 square */
enum { F_LX = 11, F_UP = 13, FIELDS = 21, NOT_USED = 255 };
typedef struct { uint8_t byte, mask; } hid_field;
typedef struct { uint16_t length; uint8_t report_id; hid_field f[FIELDS]; } hid_map;

static uint8_t bits(uint8_t v) {                                         /* 0x157a */
    uint8_t n = 0;
    for (; v; v &= v - 1) n++;
    return n;
}

static uint8_t field_of(uint16_t vid, uint16_t page, uint16_t usage) {
    if (page == 9)                                                       /* buttons in DualShock 3 order */
        switch (usage) {
        case 1: return 20; case 2: return 19; case 3: return 18; case 4: return 17; case 5: return 6; case 6: return 3;
        case 7: return 7; case 8: return 4; case 9: return 1; case 10: return 2; case 11: return 8; case 12: return 5; case 13: return 0;
        }
    else if (page == 0xff00 && vid == 0x0f0d)                            /* HORI: pressure values */
        switch (usage) {
        case 0x20: return 16; case 0x21: return 15; case 0x22: return 13; case 0x23: return 14; case 0x24: return 17; case 0x25: return 18;
        case 0x26: return 19; case 0x27: return 20; case 0x28: return 6; case 0x29: return 3; case 0x2a: return 7; case 0x2b: return 4;
        }
    else if (page == 1)
        switch (usage) {
        case 0x30: return F_LX; case 0x31: return 12; case 0x32: return 9; case 0x33: return 7; case 0x34: return 4; case 0x35: return 10;
        case 0x90: return 13; case 0x91: return 14; case 0x92: return 16; case 0x93: return 15;
        }
    return NOT_USED;
}

uint8_t hid_descriptor_parse(uint16_t vid, const uint8_t *d, uint16_t len, hid_map *map) {
    uint16_t usages[16], page = 0, usage;
    uint32_t usage_min = 0, usage_max = 0, v;
    uint8_t n = 0, size = 0, count = 0, bit = 0, byte = 0, gamepad = 0, item, i, f, data;
    map->report_id = 0;
    memset(map->f, 0, sizeof map->f);
    while (len) {                        /* an item cut off by the end makes the original run past the buffer */
        item = *d;
        data = item & 3;
        if (data == 3) data = 4;
        v = 0;
        memcpy(&v, d + 1, data);
        d += data + 1;
        len -= data + 1;
        switch (item & 0xfc) {
        case 0x04: page = v; break;
        case 0x08: if (n == 16) return 0; usages[n++] = v; break;
        case 0x18: usage_min = v; break;
        case 0x28: usage_max = v; break;
        case 0x74: size = v; break;
        case 0x94: count = v; break;
        case 0x84: if (map->f[F_LX].mask) return 1; map->report_id = v; break;      /* first usable report only */
        case 0xa4: case 0xb4: return 0;                                             /* push/pop not supported */
        case 0xa0:
            if (v != 1) break;                                                      /* application collection */
            if (map->f[F_LX].mask) return 1;
            gamepad = page == 1 && n && (usages[0] == 4 || usages[0] == 5);         /* joystick or gamepad */
            break;
        case 0x80:
            if (!gamepad) break;
            for (i = 0; i < count; i++) {
                if (i < n) usage = usages[i];
                else usage = usage_max >= usage_min ? usage_min++ : 0;
                f = field_of(vid, page, usage);
                if (page == 1 && usage == 0x39) {                                   /* hat switch */
                    if (!map->f[F_UP].mask && size == 4)
                        for (f = F_UP; f < F_UP + 4; f++) { map->f[f].byte = byte; map->f[f].mask = 0x0f << bit; }
                } else if (f != NOT_USED && bits(map->f[f].mask) < size && (size == 1 || size == 8)) {
                    map->f[f].byte = byte;
                    map->f[f].mask = size == 1 ? 1 << bit : 0xff;
                }
                bit += size;
                if (bit == 8) { byte++; bit = 0; }
            }
        }
        if (!(item & 0x0c)) { usage_min = usage_max = 0; n = 0; }                   /* main item: usages are consumed */
    }
    return map->f[F_LX].mask != 0;
}
