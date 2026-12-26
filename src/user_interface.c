/* Reconstruction of the front panel of CronusMAX PLUS v1.24: seven-segment display, two LEDs, button and the free
 * running timer, 0xce58-0xceb6 and 0xeb80-0xef60.
 * Checked by tests/verify_system.mjs against the original machine code. */
#include <stdint.h>
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>

/* ---- timer 1: 15.625 kHz, 64 us per tick ------------------------------------------------------------ */

void timer_init(void) { TCCR1B |= 5; }                                   /* 0xce58, F_CPU / 1024 */

uint16_t ticks_since(uint16_t now, uint16_t then) {                      /* 0xce64, one tick short after overflow */
    return now >= then ? now - then : 0xffff - then + now;
}

void delay_ticks(uint16_t ticks) {                                       /* 0xce7e */
    uint16_t start = TCNT1;
    while (ticks_since(TCNT1, start) < ticks);
}

/* ---- button on PE6 ---------------------------------------------------------------------------------- */

enum { BUTTON_IDLE, BUTTON_PRESSED, BUTTON_HELD, BUTTON_RELEASED };
extern volatile uint16_t button_time;                                    /* @0x0147 */
extern volatile uint8_t button_state;                                    /* @0x0149 */

void button_init(void) { EICRB |= 0x10; EIMSK |= 0x40; }                 /* 0xeb80, INT6 on any edge */

uint8_t button_event(void) {                                             /* 0xeb8e, press and release are seen once */
    uint8_t s = button_state;
    if (s == BUTTON_PRESSED) button_state = BUTTON_HELD;
    else if (s == BUTTON_RELEASED) button_state = BUTTON_IDLE;
    return s;
}

uint16_t button_ticks(void) { return ticks_since(TCNT1, button_time); }  /* 0xebb0 */

void button_set(uint8_t state) {                                         /* 0xebc6, from the PC or a pad button */
    if (state == BUTTON_PRESSED) { button_time = TCNT1; button_state = BUTTON_PRESSED; }
    else button_state = BUTTON_RELEASED;
}

void button_isr(void) {                                                  /* 0xebea, INT6 */
    EIMSK &= ~0x40;
    if (PINE & 0x40) { button_time = TCNT1; button_state = BUTTON_PRESSED; }
    else button_state = BUTTON_RELEASED;
    EIMSK |= 0x40;
}

/* ---- display ---------------------------------------------------------------------------------------- */

typedef struct { uint8_t code, unused; uint16_t ms; } frame;             /* in flash, code 0 ends an animation */

extern uint8_t segments_off;                                             /* @0x0109, 0xfe = the dot (PF0) is lit */
extern const frame *next_frame, *animation;                              /* @0x014a, 0x014c */
extern volatile uint16_t frame_left;                                     /* @0x1787, ms */

void display_init(void) {                                                /* 0xec2c */
    MCUCR |= 0x80; MCUCR |= 0x80;                                        /* JTAG off: its pins are on port F */
    DDRF = 0xff;
    PORTF = 0xff;
    TCCR3B |= 0x0d;                                                      /* CTC, 25.6 ms */
    TCNT3 = 0;
    OCR3A = 400;
}

void set_led(uint8_t which, uint8_t on) {                                /* 0xec5e: 1 = PF0, 2 = PE7, active low */
    if (which != 1) { if (on) PORTE &= 0x7f; else PORTE |= 0x80; return; }
    segments_off = on ? 0xfe : 0xff;
    if (on) PORTF &= 0xfe; else PORTF |= 1;
}

enum { SHOW_E1 = 1, SHOW_CHIP, SHOW_E3, SHOW_CHIP_2, SHOW_E4, SHOW_UP, SHOW_E, SHOW_AU, SHOW_SPINNER, SHOW_S1 };
uint8_t is_locked(void);                                                 /* 0x107c4 */

const frame *find_animation(uint8_t n) {                                 /* 0xec86 */
    switch (n) {
    case SHOW_E1: return (const frame *)0x10ad;                          /* no ISP1161 */
    case SHOW_CHIP: return (const frame *)0x109f;                        /* E2: fuses or chip check */
    case SHOW_E3: return (const frame *)0x1091;
    case SHOW_CHIP_2: return is_locked() ? (const frame *)0x1091 : (const frame *)0x109f;
    case SHOW_E4: return (const frame *)0x1083;                          /* out of memory */
    case SHOW_UP: return (const frame *)0x1075;
    case SHOW_AU: return (const frame *)0x1059;                          /* the console needs authentication */
    case SHOW_SPINNER: return (const frame *)0x1027;                     /* waiting for a pad or the console */
    case SHOW_S1: return (const frame *)0x1067;
    }
    return (const frame *)0x10bb;                                        /* E: unsupported pad */
}

/* Segment masks, 0 = lit. Codes 1..6 and 10..16 are symbols and the running light, the rest is ASCII. */
static const uint8_t glyphs[][2] PROGMEM = {
    {1, 0xef}, {2, 0x6f}, {3, 0x6d}, {4, 0x7d}, {5, 0xfd}, {6, 0xed}, {10, 0xef}, {11, 0xc7}, {12, 0xd7}, {13, 0x93}, {14, 0xbb},
    {15, 0xb9}, {16, 0xfd}, {'0', 0x81}, {'1', 0xf3}, {'2', 0x49}, {'3', 0x61}, {'4', 0x33}, {'5', 0x25}, {'6', 0x05}, {'7', 0xf1},
    {'8', 0x01}, {'9', 0x21}, {'A', 0x11}, {'C', 0x8d}, {'E', 0x0d}, {'F', 0x1d}, {'P', 0x19}, {'S', 0x25}, {'t', 0x0f}, {'U', 0x83}
};

void display(uint8_t code) {                                             /* 0xece4 */
    uint_farptr_t p = pgm_get_far_address(glyphs);
    uint8_t i, mask = 0xff;
    for (i = 0; i < sizeof glyphs; i += 2) if (pgm_read_byte_far(p + i) == code) mask = pgm_read_byte_far(p + i + 1);
    PORTF = segments_off & mask;
}

void show(uint8_t code) {                                                /* 0xee38, stops an animation */
    if (TIMSK3 & 2) { TIMSK3 &= 0xfd; frame_left = 0; }
    display(code);
}

void animate(const frame *a) {                                           /* 0xee58, 0 = next frame */
    const frame *f;
    if (a) {
        if (a != animation) next_frame = animation = a;
        TIMSK3 |= 2;
        TCNT3 = 0;
    }
    f = next_frame;
    display(pgm_read_byte(&f->code));
    frame_left = pgm_read_word(&f->ms);
    next_frame = pgm_read_byte(&f[1].code) ? f + 1 : animation;
}

void animation_isr(void) {                                               /* 0xeed8, TIMER3_COMPA */
    TIMSK3 &= 0xfd;
    if (frame_left < 26) animate(0); else frame_left -= 25;
    TIMSK3 |= 2;
}
