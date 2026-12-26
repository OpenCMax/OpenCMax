/* Reconstruction of the controller path of CronusMAX PLUS v1.24, report formats only; the functions of the original
 * that call them are in controller_io.c.
 * Behaviour is checked against
 * the original machine code by tests/verify_controller_pipeline.mjs.
 *   decode_report()      0x55f8, wired report formats and the generic HID table
 *   encode_report()      0x3254 */
#include <stdint.h>
#include <avr/pgmspace.h>

typedef struct { int8_t cur, prev; uint16_t t; } io_cell;      /* @0x06a7, 30 cells */
enum { GUIDE, BACK, START, RB, RT, RS, LB, LT, LS, RX, RY, LX, LY,
       UP, DOWN, LEFT, RIGHT, Y, B, A, X, ACCX, ACCY, ACCZ, GYROX, GYROY, GYROZ, TOUCH, TOUCHX, TOUCHY, NCELL };
enum { PAD_PS3 = 2, PAD_X360 = 3, PAD_HID = 6, PAD_PS4 = 7, PAD_XB1 = 8,    /* @0x04f9 */
       PAD_WII = 0x12, PAD_WIIU_PRO = 0x14 };                              /* @0x04fa = 2, 4 */
enum { EXT_NONE, EXT_NUNCHUK, EXT_CLASSIC };                               /* @0x04fb */
enum { CON_PS3 = 1, CON_X360, CON_PS4, CON_XB1 };                          /* @0x0158 */
typedef struct { uint8_t offset, mask; } hid_field;                        /* @0x0507 */

typedef struct { int16_t zero, range; } accel_cal;                         /* @0x0532, nunchuk @0x053e */

#define TICKS_4S 62100u            /* 4000 ms * 15.525 */
#define BTN(byte, bit) (((byte) & (1 << (bit))) ? 100 : 0)

static int16_t le16(const uint8_t *p) { return (int16_t)(p[0] | (uint16_t)p[1] << 8); }
static int8_t axis_u8(uint8_t v) { return (int8_t)(int16_t)(v / 1.275f - 100.0f); }
static int8_t trig_u8(uint8_t v) { return (int8_t)(int16_t)(v / 2.55f); }

static uint16_t ticks_since(uint16_t now, uint16_t then) {           /* 0xce64 */
    return now >= then ? now - then : now + (0xffff - then);
}

static void hat(io_cell *c, uint8_t h) {
    c[UP].cur    = (h == 7 || h == 0 || h == 1) ? 100 : 0;
    c[RIGHT].cur = (h >= 1 && h <= 3) ? 100 : 0;
    c[DOWN].cur  = (h >= 3 && h <= 5) ? 100 : 0;
    c[LEFT].cur  = (h >= 5 && h <= 7) ? 100 : 0;
}

static void hold(io_cell *c, uint16_t now) {                  /* press time, saturated at 4 s */
    if (!c->cur) return;
    if (!c->prev) c->t = now;
    else if (ticks_since(now, c->t) > TICKS_4S) c->t = ticks_since(now, TICKS_4S);
}

/* 25 = 1 g; without calibration data a resting controller is reported */
static int8_t accel(const accel_cal *k, int16_t v) { return (int8_t)((int16_t)((v - k->zero) * 25) / k->range); }
static void accel_rest(io_cell *c) { c[0].cur = 0; c[1].cur = 0; c[2].cur = -25; }

static int8_t wiiu_axis(const uint8_t *p) {                  /* 1024..3072 -> -100..100 */
    uint16_t v = (uint16_t)(uint32_t)(le16(p) / 10.24f);
    return (int8_t)((v < 100 ? 100 : v > 300 ? 300 : v) - 200);
}

static void wii_pointer(const uint8_t *r, io_cell *c) {      /* two IR dots of the sensor bar */
    uint16_t x1 = r[5] | (r[7] & 0x30) << 4, y1 = r[6] | (r[7] & 0xc0) << 2;
    uint16_t x2 = r[8] | (r[7] & 0x03) << 8, y2 = r[9] | (r[7] & 0x0c) << 6;
    int16_t dx, dy;
    c[TOUCHX].t = x1;                                        /* cell time is used as scratch */
    if (x1 >= 0x3ff || x2 >= 0x3ff) {                        /* a dot is lost: keep position */
        c[TOUCHX].cur = c[TOUCHX].prev; c[TOUCHY].cur = c[TOUCHY].prev; c[TOUCHX].t = 0xffff;
        return;
    }
    c[TOUCHY].t = y1;
    dx = x2 - x1; if (dx < 0) dx = -dx;
    dy = y2 - y1; if (dy < 0) dy = -dy;
    c[TOUCHX].cur = (int8_t)(int16_t)((uint16_t)(x1 + x2 - dx) / 2 / ((1024.0f - dx) / 201.0f) - 100.0f);
    c[TOUCHY].cur = (int8_t)(int16_t)((uint16_t)(y1 + y2 - dy) / 2 / ((768.0f - dy) / 201.0f) - 100.0f);
}

#define NBTN(byte, bit) (((byte) & (1 << (bit))) ? 0 : 100)  /* active low */
static void read_wii(const uint8_t *r, io_cell *c, uint8_t ext, const accel_cal *cal) {
    c[GUIDE].cur = BTN(r[1], 7); c[BACK].cur = BTN(r[1], 4); c[START].cur = BTN(r[0], 4);
    c[RS].cur = BTN(r[1], 1); c[LS].cur = BTN(r[1], 0);       /* "1", "2" */
    c[UP].cur = BTN(r[0], 3); c[DOWN].cur = BTN(r[0], 2); c[LEFT].cur = BTN(r[0], 0); c[RIGHT].cur = BTN(r[0], 1);
    c[B].cur = BTN(r[1], 2); c[A].cur = BTN(r[1], 3);
    if (cal) {
        c[ACCX].cur = (int8_t)((int16_t)((cal[0].zero - (r[2] << 2 | (r[0] >> 5 & 3))) * 25) / cal[0].range);
        c[ACCY].cur = (int8_t)((int16_t)((cal[1].zero - (r[3] << 2 | (r[1] >> 4 & 2))) * 25) / cal[1].range);
        c[ACCZ].cur = (int8_t)((int16_t)((cal[2].zero - (r[4] << 2 | (r[1] >> 5 & 2))) * 25) / cal[2].range);
    } else accel_rest(c + ACCX);
    wii_pointer(r, c);
    if (ext == EXT_NUNCHUK) {
        c[LB].cur = NBTN(r[20], 1); c[LT].cur = NBTN(r[20], 0);                     /* C, Z */
        c[LX].cur = axis_u8(r[15]); c[LY].cur = -axis_u8(r[16]);
        if (cal) {
            cal += 3;
            c[GYROY].cur = (int8_t)((int16_t)((cal[0].zero - (r[17] << 2 | (r[20] >> 2 & 3))) * 25) / cal[0].range);
            c[GYROZ].cur = (int8_t)((int16_t)((cal[1].zero - (r[18] << 2 | (r[20] >> 4 & 3))) * 25) / cal[1].range);
            c[TOUCH].cur = (int8_t)((int16_t)((cal[2].zero - (r[19] << 2 | r[20] >> 6)) * 25) / cal[2].range);
        } else accel_rest(c + GYROY);
    } else if (ext == EXT_CLASSIC) {                          /* shared buttons are OR-ed with the remote */
        c[GUIDE].cur |= NBTN(r[19], 3); c[BACK].cur |= NBTN(r[19], 4); c[START].cur |= NBTN(r[19], 2);
        c[RB].cur = NBTN(r[20], 2); c[LB].cur = NBTN(r[20], 7);                     /* ZR, ZL */
        c[RT].cur = !(r[19] & 0x02) ? 100 : (int8_t)(int16_t)((r[18] & 0x1f) * 3.23f);
        c[LT].cur = !(r[19] & 0x20) ? 100 : (int8_t)(int16_t)(((r[17] & 0x60) >> 2 | r[18] >> 5) * 3.23f);
        c[RX].cur = (int8_t)(int16_t)(((r[15] & 0xc0) >> 3 | (r[16] & 0xc0) >> 5 | r[17] >> 7) * 6.46f - 100.0f);
        c[RY].cur = (int8_t)(int16_t)-((r[17] & 0x1f) * 6.46f - 100.0f);
        c[LX].cur = (int8_t)(int16_t)((r[15] & 0x3f) * 3.18f - 100.0f);
        c[LY].cur = (int8_t)(int16_t)-((r[16] & 0x3f) * 3.18f - 100.0f);
        c[UP].cur |= NBTN(r[20], 0); c[DOWN].cur |= NBTN(r[19], 6); c[LEFT].cur |= NBTN(r[20], 1); c[RIGHT].cur |= NBTN(r[19], 7);
        c[Y].cur = NBTN(r[20], 3); c[B].cur |= NBTN(r[20], 6); c[A].cur |= NBTN(r[20], 4); c[X].cur = NBTN(r[20], 5);
    }
}

static void read_wiiu_pro(const uint8_t *r, io_cell *c, uint8_t ext) {
    c[GUIDE].cur = BTN(r[1], 7); c[BACK].cur = BTN(r[1], 4); c[START].cur = BTN(r[0], 4);
    if (ext != EXT_CLASSIC) return;                           /* extension not identified yet */
    c[RB].cur = NBTN(r[10], 1); c[RT].cur = NBTN(r[11], 2); c[RS].cur = NBTN(r[12], 0);
    c[LB].cur = NBTN(r[10], 5); c[LT].cur = NBTN(r[11], 7); c[LS].cur = NBTN(r[12], 1);
    c[LX].cur = wiiu_axis(r + 2); c[RX].cur = wiiu_axis(r + 4);
    c[LY].cur = -wiiu_axis(r + 6); c[RY].cur = -wiiu_axis(r + 8);
    c[UP].cur = NBTN(r[11], 0); c[DOWN].cur = NBTN(r[10], 6); c[LEFT].cur = NBTN(r[11], 1); c[RIGHT].cur = NBTN(r[10], 7);
    c[Y].cur = NBTN(r[11], 3); c[B].cur = NBTN(r[11], 6); c[A].cur = NBTN(r[11], 4); c[X].cur = NBTN(r[11], 5);
}

/* cal: NULL when no calibration has been read (@0x0531 == 0) */
void decode_report(uint8_t type, const uint8_t *r, const hid_field *map, io_cell *c, uint16_t now,
                     uint8_t ext, const accel_cal *cal) {
    uint8_t i;
    for (i = 0; i < NCELL; i++) c[i].prev = c[i].cur;
    switch (type) {
    case PAD_PS3:
        c[GUIDE].cur = BTN(r[2], 0); c[BACK].cur = BTN(r[0], 0); c[START].cur = BTN(r[0], 3);
        c[LS].cur = BTN(r[0], 1);    c[RS].cur = BTN(r[0], 2);
        c[LT].cur = trig_u8(r[16]);  c[RT].cur = trig_u8(r[17]);
        c[LB].cur = trig_u8(r[18]);  c[RB].cur = trig_u8(r[19]);
        c[LX].cur = axis_u8(r[4]);   c[LY].cur = axis_u8(r[5]);
        c[RX].cur = axis_u8(r[6]);   c[RY].cur = axis_u8(r[7]);
        c[UP].cur = trig_u8(r[12]);  c[RIGHT].cur = trig_u8(r[13]);
        c[DOWN].cur = trig_u8(r[14]); c[LEFT].cur = trig_u8(r[15]);
        c[Y].cur = trig_u8(r[20]);   c[B].cur = trig_u8(r[21]);
        c[A].cur = trig_u8(r[22]);   c[X].cur = trig_u8(r[23]);
        if (cal) for (i = 0; i < 3; i++) c[ACCX + i].cur = accel(cal + i, r[39 + 2 * i] << 8 | r[40 + 2 * i]);
        else accel_rest(c + ACCX);
        c[GYROX].cur = 0;
        break;
    case PAD_X360:
    case PAD_XB1: {
        const uint8_t one = type == PAD_XB1;
        const uint8_t pad = one ? r[2] : r[0], face = r[1], *ax = one ? r + 7 : r + 4;
        c[UP].cur = BTN(pad, 0); c[DOWN].cur = BTN(pad, 1); c[LEFT].cur = BTN(pad, 2); c[RIGHT].cur = BTN(pad, 3);
        c[LS].cur = BTN(pad, 6); c[RS].cur = BTN(pad, 7);
        c[A].cur = BTN(face, 4); c[B].cur = BTN(face, 5); c[X].cur = BTN(face, 6); c[Y].cur = BTN(face, 7);
        if (one) {
            c[GUIDE].cur = BTN(r[0], 0); c[BACK].cur = BTN(face, 3); c[START].cur = BTN(face, 2);
            c[LB].cur = BTN(pad, 4); c[RB].cur = BTN(pad, 5);
            c[LT].cur = (r[19] & 0x80) ? 100 : (int8_t)(int16_t)(le16(r + 3) / 10.23f);
            c[RT].cur = (r[19] & 0x40) ? 100 : (int8_t)(int16_t)(le16(r + 5) / 10.23f);
        } else {
            c[GUIDE].cur = BTN(face, 2); c[BACK].cur = BTN(pad, 5); c[START].cur = BTN(pad, 4);
            c[LB].cur = BTN(face, 0); c[RB].cur = BTN(face, 1);
            c[LT].cur = trig_u8(r[2]); c[RT].cur = trig_u8(r[3]);
        }
        if (one) {                    /* extra bits 1, 3, 0, 2 of byte 29: presumably Elite paddles */
            c[GYROX].cur = BTN(r[29], 1); c[GYROY].cur = BTN(r[29], 3); c[GYROZ].cur = BTN(r[29], 0); c[TOUCH].cur = BTN(r[29], 2);
        }
        c[LX].cur = le16(ax) / 327;     c[LY].cur = le16(ax + 2) / -327;
        c[RX].cur = le16(ax + 4) / 327; c[RY].cur = le16(ax + 6) / -327;
        break; }
    case PAD_PS4:
        c[LX].cur = axis_u8(r[0]); c[LY].cur = axis_u8(r[1]); c[RX].cur = axis_u8(r[2]); c[RY].cur = axis_u8(r[3]);
        hat(c, r[4] & 0x0f);
        c[X].cur = BTN(r[4], 4); c[A].cur = BTN(r[4], 5); c[B].cur = BTN(r[4], 6); c[Y].cur = BTN(r[4], 7);
        c[LB].cur = BTN(r[5], 0); c[RB].cur = BTN(r[5], 1); c[BACK].cur = BTN(r[5], 4); c[START].cur = BTN(r[5], 5);
        c[LS].cur = BTN(r[5], 6); c[RS].cur = BTN(r[5], 7); c[GUIDE].cur = BTN(r[6], 0);
        c[LT].cur = trig_u8(r[7]); c[RT].cur = trig_u8(r[8]);
        c[TOUCH].cur = BTN(r[6], 1);
        c[ACCX].cur = le16(r + 18) / 327;  c[ACCY].cur = le16(r + 22) / 327;  c[ACCZ].cur = le16(r + 20) / 327;
        c[GYROX].cur = le16(r + 12) / 327; c[GYROY].cur = le16(r + 16) / 327; c[GYROZ].cur = le16(r + 14) / 327;
        c[TOUCHX].cur = (int8_t)(int16_t)((le16(r + 35) & 0x0fff) / 9.595f - 100.0f);
        c[TOUCHY].cur = (int8_t)(int16_t)((r[37] << 4 | r[36] >> 4) / 4.705f - 100.0f);
        hold(c + TOUCH, now);
        break;
    case PAD_HID:                    /* layout produced by the HID descriptor parser 0x1594 */
        for (i = 0; i <= X; i++) {
            const uint8_t v = r[map[i].offset], m = map[i].mask;
            if (m == 0xff) c[i].cur = (i >= RX && i <= LY) ? axis_u8(v) : trig_u8(v);
            else if (m == 0x0f) hat(c, v & 0x0f);
            else if (m == 0xf0) hat(c, v >> 4);
            else c[i].cur = (v & m) ? 100 : 0;
            if ((m == 0x0f || m == 0xf0) && i == UP) i = RIGHT;
        }
        accel_rest(c + ACCX); c[GYROX].cur = 0;
        break;
    case PAD_WII: read_wii(r, c, ext, cal); break;
    case PAD_WIIU_PRO: read_wiiu_pro(r, c, ext); break;
    }
    for (i = 0; i <= X; i++) hold(c + i, now);
}

#define V(n) (remap[n]->cur)
#define BIT(n, b) (V(n) ? 1 << (b) : 0)
static uint8_t out_u8(int8_t v) { return (uint8_t)(uint32_t)(int32_t)(v * 2.55f); }
static uint8_t out_axis(int8_t v) { return (uint8_t)(uint32_t)((v + 100) * 1.275f); }
static void put16(uint8_t *p, int16_t v) { p[0] = v; p[1] = (uint16_t)v >> 8; }

/* raw: current controller report (motion and touch are passed through for a DualShock 4)
 * battery: level 0..10; charging: nonzero when on cable (@0x05a4, @0x05a5) */
uint8_t encode_report(uint8_t con, io_cell *const *remap, uint8_t *o, const uint8_t *raw,
                             uint8_t pad_is_ds4, uint8_t battery, uint8_t charging) {
    uint8_t i, n = con == CON_X360 ? 20 : con == CON_PS3 ? 49 : con == CON_PS4 ? 64 : 18;
    uint8_t dpad = BIT(UP, 0) | BIT(DOWN, 1) | BIT(LEFT, 2) | BIT(RIGHT, 3);
    uint8_t face = BIT(A, 4) | BIT(B, 5) | BIT(X, 6) | BIT(Y, 7);
    for (i = 0; i < n; i++) o[i] = 0;
    switch (con) {
    case CON_X360:
        o[1] = 0x14;
        o[2] = dpad | BIT(START, 4) | BIT(BACK, 5) | BIT(LS, 6) | BIT(RS, 7);
        o[3] = face | BIT(LB, 0) | BIT(RB, 1) | BIT(GUIDE, 2);
        o[4] = out_u8(V(LT)); o[5] = out_u8(V(RT));
        put16(o + 6, V(LX) * 327); put16(o + 8, V(LY) * -327);
        put16(o + 10, V(RX) * 327); put16(o + 12, V(RY) * -327);
        break;
    case CON_XB1:
        o[0] = 0x20; o[3] = 0x0e;
        o[4] = face | BIT(START, 2) | BIT(BACK, 3);
        o[5] = dpad | BIT(LB, 4) | BIT(RB, 5) | BIT(LS, 6) | BIT(RS, 7);
        put16(o + 6, (int16_t)(V(LT) * 10.230244f)); put16(o + 8, (int16_t)(V(RT) * 10.230244f));
        put16(o + 10, V(LX) * 327); put16(o + 12, V(LY) * -327);
        put16(o + 14, V(RX) * 327); put16(o + 16, V(RY) * -327);
        break;
    case CON_PS3: {
        static const uint8_t tail[] PROGMEM = {3, 0xee, 0x16, 0, 0, 0, 0, 0x33, 4, 0x77, 0, 0x40};
        static const uint8_t order[] PROGMEM = {UP, RIGHT, DOWN, LEFT, LT, RT, LB, RB, Y, B, A, X};
        o[0] = 1;
        o[2] = BIT(BACK, 0) | BIT(LS, 1) | BIT(RS, 2) | BIT(START, 3) | BIT(UP, 4) | BIT(RIGHT, 5) | BIT(DOWN, 6) | BIT(LEFT, 7);
        o[3] = BIT(LT, 0) | BIT(RT, 1) | BIT(LB, 2) | BIT(RB, 3) | BIT(Y, 4) | BIT(B, 5) | BIT(A, 6) | BIT(X, 7);
        o[4] = BIT(GUIDE, 0);
        o[6] = out_axis(V(LX)); o[7] = out_axis(V(LY)); o[8] = out_axis(V(RX)); o[9] = out_axis(V(RY));
        for (i = 0; i < 12; i++) { o[14 + i] = out_u8(V(pgm_read_byte_far(pgm_get_far_address(order) + i))); o[29 + i] = pgm_read_byte_far(pgm_get_far_address(tail) + i); }
        o[30] = charging ? 0xee : (battery + 1) >> 1;
        for (i = 0; i < 3; i++) {                    /* accelerometer, 512 = rest */
            int16_t v = V(ACCX + i) * 112 / 25 + 512;
            o[41 + 2 * i] = (uint16_t)v >> 8; o[42 + 2 * i] = v;
        }
        break; }
    case CON_PS4: {
        uint8_t h = 8;
        if (V(UP)) h = V(LEFT) ? 7 : V(RIGHT) ? 1 : 0;
        else if (V(DOWN)) h = V(LEFT) ? 5 : V(RIGHT) ? 3 : 4;
        else if (V(LEFT)) h = 6;
        else if (V(RIGHT)) h = 2;
        o[0] = 1;
        o[1] = out_axis(V(LX)); o[2] = out_axis(V(LY)); o[3] = out_axis(V(RX)); o[4] = out_axis(V(RY));
        o[5] = h | BIT(X, 4) | BIT(A, 5) | BIT(B, 6) | BIT(Y, 7);
        o[6] = BIT(LB, 0) | BIT(RB, 1) | BIT(LT, 2) | BIT(RT, 3) | BIT(BACK, 4) | BIT(START, 5) | BIT(LS, 6) | BIT(RS, 7);
        o[7] = BIT(GUIDE, 0) | BIT(TOUCH, 1) | (raw[6] & 0xfc);
        o[8] = out_u8(V(LT)); o[9] = out_u8(V(RT));
        o[10] = raw[9]; o[11] = raw[10];
        for (i = 13; i < 25; i++) o[i] = raw[i - 1];                    /* gyroscope, accelerometer */
        o[30] = battery * 9 / 10 | (charging ? 0x10 : 0);
        if (pad_is_ds4) for (i = 0; i < 20; i++) o[32 + i] = raw[31 + i];     /* touch points */
        else o[35] = o[39] = o[44] = o[48] = 0x80;                      /* no finger */
        if (remap[TOUCHY]->t == 0xffff) {                               /* position set by the script */
            uint16_t x = (uint16_t)(uint32_t)((V(TOUCHX) + 100) * 9.595f), y = (uint16_t)(uint32_t)((V(TOUCHY) + 100) * 4.705f);
            remap[TOUCHY]->t = 0;
            o[35] = (o[35] + 1) & 0x7f;
            o[36] = x; o[37] = (x >> 8 & 0x0f) | y << 4; o[38] = y >> 4;
        }
        break; }
    }
    return n;
}
