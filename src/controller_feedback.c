/* Reconstruction: rumble / LED packets sent to the controller, CronusMAX PLUS v1.24.
 * Checked against the machine code by
 * tests/verify_controller_pipeline.mjs. Each function returns the packet length. */
#include "version.h"
#include <stdint.h>
#include <string.h>
#include <avr/pgmspace.h>

typedef struct {            /* @0x01e2 */
    uint8_t turn_off;       /* +0 */
    uint8_t unk1[5];
    uint8_t led[4];         /* +6: 0 off, 1 on, 2 fast blink, 3 slow blink */
    uint8_t led_changed;    /* +10 */
    uint8_t scale_bypass;   /* +11: nonzero = send rumble unscaled */
    uint8_t rumble[4];      /* +12: two main motors, then two Xbox One triggers */
    uint8_t rumble_changed; /* +16 */
    uint8_t scale_percent;  /* +17: 100 = unchanged */
} feedback;

static uint8_t scaled(const feedback *f, uint8_t i) {                       /* 0x43be */
    uint8_t v = f->rumble[i];
    uint16_t s;
    if (!v || f->scale_percent == 100 || f->scale_bypass) return v;
    s = (uint16_t)v * f->scale_percent / 100;
    return s > 255 ? 255 : s;
}

#if FIRMWARE_VERSION >= 150
uint8_t light_motor(void);                                               /* dualsense.c */
#define LIGHT(f) light_motor()
#else
#define LIGHT(f) scaled(f, 1)
#endif

uint8_t x360_led(const feedback *f, uint8_t wireless, uint8_t *p) {         /* 0xa886 */
    uint8_t i, *cmd = p + 2;
    if (wireless) { memset(p, 0, 12); p[2] = 8; p[3] = 0x40; cmd = p + 3; }
    else { p[0] = 1; p[1] = 3; p[2] = 0; }
    for (i = 0; i < 4; i++)
        if (f->led[i]) { *cmd |= (f->led[i] == 1 ? 6 : 2) + i; break; }
    return wireless ? 12 : 3;
}

uint8_t x360_rumble(const feedback *f, uint8_t wireless, uint8_t *p) {      /* 0xa938 */
    memset(p, 0, 12);
    if (wireless) {
        p[1] = 1; p[2] = 0x0f; p[3] = 0xc0;
        p[5] = scaled(f, 0); p[6] = LIGHT(f);
        return 12;
    }
    p[1] = 8; p[3] = scaled(f, 0); p[4] = LIGHT(f);
    return 8;
}

uint8_t xb1_rumble(const feedback *f, uint8_t *p) {                         /* 0xa43a */
    static const uint8_t t[13] PROGMEM = {9, 0, 0, 9, 0, 0x0f, 0, 0, 0, 0, 0xff, 0, 0};
    memcpy_PF(p, pgm_get_far_address(t), 13);
    p[6] = f->rumble[3]; p[7] = f->rumble[2];     /* triggers are not scaled */
    p[8] = scaled(f, 0); p[9] = LIGHT(f);
    return 13;
}

uint8_t ps4_output(const feedback *f, uint8_t brightness, uint8_t *p) {     /* 0x9bf2 */
    memset(p, 0, 32);
    p[0] = 5; p[1] = 3;
    if (f->turn_off) p[2] = 0xff;
    p[4] = LIGHT(f); p[5] = scaled(f, 0);
    if (f->led[0]) p[8] |= brightness;                              /* blue */
    if (f->led[1]) p[6] |= brightness;                              /* red */
    if (f->led[2]) p[7] |= brightness;                              /* green */
    if (f->led[3]) { p[6] |= brightness; p[8] |= brightness; }      /* red + blue */
    return 32;
}

uint8_t ps3_output(const feedback *f, uint8_t *p) {                         /* 0x9f04 */
    static const uint8_t steady[5] PROGMEM = {0xff, 0, 1, 0, 1}, blink[2][4] PROGMEM = {{0x03, 0xeb, 0x7d, 0x7d}, {0x27, 0x10, 0x32, 0x32}};
    uint8_t i;
    memset(p, 0, 49);
    p[0] = 1; p[2] = 0x96; p[4] = 0x96;
    p[3] = scaled(f, 1); p[5] = scaled(f, 0);
    for (i = 0; i < 4; i++) {
        uint8_t *b = p + 26 - 5 * i;              /* LED blocks are stored in reverse */
        memcpy_PF(b, pgm_get_far_address(steady), 5);
        if (!f->led[i]) continue;
        p[10] |= 2 << i;
        if (f->led[i] == 2 || f->led[i] == 3) memcpy_PF(b + 1, pgm_get_far_address(blink) + 4 * (f->led[i] - 2), 4);   /* fast, slow */
    }
    return 49;
}
