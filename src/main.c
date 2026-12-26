/* Reconstruction of main() of CronusMAX PLUS v1.24, 0x1bc0-0x2048.
 * The fuse check at start is only marked (fuse_check). Checked by tests/verify_system.mjs. */
#include "version.h"
#include <stdint.h>
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/wdt.h>

typedef struct { int8_t cur, prev; uint16_t t; } io_cell;
typedef struct { uint8_t turn_off, led_console[4], led_override, led[4], led_changed; } feedback;
typedef struct { uint8_t raw, level, charging, changed; } pad_battery;

extern int16_t period_offset;         /* @0x0140, set by a script */
extern void *session;                 /* @0x0153 */
extern uint8_t ctrl_button;           /* @0x0155 */
extern uint8_t ctrl_button_down;      /* @0x0156 */
extern uint8_t xb1_sequence;          /* @0x1da1 */

/* Status bits: link_status | get_pad_status | pc_status */
enum { PC_MONITOR = 1, PC_SCRIPT = 2, PC_HOLD = 4, PAD_READY = 8, PAD_UNSUPPORTED = 0x10, CONSOLE_READY = 0x20, CONSOLE_WAITS = 0x40, CONSOLE_AUTH = 0x80 };
enum { DO_INPUT = 1, DO_INPUT_OUTPUT = 2, DO_PC_CONTROLS = 4, DO_NEW_SETTINGS = 6 };
enum { PERIOD = 156, LONG_PRESS = 23288, UNKNOWN = 0xffff };             /* ticks: 10 ms (155.25), 1.5 s (23287.5) */

uint8_t board_init(void);                                                /* 0x2140 */
void timer_init(void), display_init(void), board_leds_init(void), button_init(void), usb_init(void);
void alloc_session(void *where);                                         /* 0x10aa0 */
void fuse_check(void);                                                   /* not reconstructed */
feedback *feedback_resend(uint8_t now);
void usb_host_init(feedback *f), set_console_type(uint8_t type, pad_battery *b), gpc_init(feedback *f), leds_to_porte(feedback *f);
pad_battery *battery_resend(uint8_t now);
uint8_t load_console(void), load_last_slot(void), load_options(void), load_ctrl_button(void);
void load_led_settings(void), load_idle_minutes(void), load_gpc_slot(uint8_t slot), save_last_slot(uint8_t slot), gpc_next_slot(void);
uint8_t process_pc_command(void), link_status(void), get_pad_status(void), pc_status(void), get_active_slot(void);
const void *find_animation(uint8_t n);
void animate(const void *a), show(uint8_t code), set_led(uint8_t which, uint8_t on), select_rumble_scale(void);
uint8_t button_event(void);
uint16_t button_ticks(void), ticks_since(uint16_t now, uint16_t then);
void button_set(uint8_t state);
io_cell **gpc_outputs(void);                                             /* 0xcf0e */
void read_controller(io_cell *io, uint16_t now);                         /* 0x55f8 */
io_cell **gpc_runtime_step(const io_cell *in, uint16_t now, uint16_t elapsed);
void build_console_report(io_cell **out);                                /* 0x3254 */
uint8_t pc_send_input(uint16_t loop_ticks, uint8_t status, const io_cell *io);
void pc_send_output(io_cell **out);

static void halt(uint8_t error) {                                        /* the ISP1161 and USB are off, the display shows the error */
    cli();
    wdt_disable();
    EIMSK &= ~0x06;
    TIMSK3 &= ~2;
    EIMSK &= ~0x40;
    UDCON = 1;
    UDIEN = 0;
    USBCON = 0x20;
    display_init();
    sei();
    animate(find_animation(error));
    while (UDCON);
}

static void show_status(uint8_t s) {
    if (s & PAD_UNSUPPORTED) animate(find_animation(7));
    else if (s & CONSOLE_WAITS) animate(find_animation(8));
    else if (s & PC_HOLD) show(3);
    else if (s & PC_SCRIPT) show(6);
    else if (s & PAD_READY && s & (CONSOLE_READY | PC_MONITOR)) show('0' + get_active_slot());
    else animate(find_animation(9));
    set_led(1, (s & (CONSOLE_READY | CONSOLE_WAITS | CONSOLE_AUTH)) != CONSOLE_READY);
    set_led(2, (s & (PAD_READY | PAD_UNSUPPORTED)) != PAD_READY);
    select_rumble_scale();
}

/* Long press: no script. Short press: next slot, or back to the slot after a script uploaded from the PC */
static void handle_button(uint8_t s) {
    uint8_t e = button_event();
    if (e == 2) {
        if (get_active_slot() && button_ticks() >= LONG_PRESS) { load_gpc_slot(0); save_last_slot(0); }
    } else if (e == 3 && button_ticks() < LONG_PRESS) {
        if (s & PC_SCRIPT) load_gpc_slot(load_last_slot());
        else if (!(s & PC_HOLD) && s & PAD_READY && s & (CONSOLE_READY | PC_MONITOR)) { gpc_next_slot(); save_last_slot(get_active_slot()); }
    }
}

/* Guide button together with the chosen one acts as the button of the device; the console does not see them */
static void handle_ctrl_button(io_cell *io) {
    if (!ctrl_button) return;
    if (io[0].cur && io[ctrl_button].cur) {
        if (!ctrl_button_down) { button_set(1); ctrl_button_down = 1; }
        io[0].cur = 0;
        io[ctrl_button].cur = 0;
    } else if (ctrl_button_down) { button_set(3); ctrl_button_down = 0; }
}

void firmware_main(void) {                                               /* 0x1bc0 */
    io_cell io[37], **out = 0;
    uint16_t last = 0, elapsed, loop_ticks = 0;                          /* loop_ticks: first look at the clock after a pass */
    uint8_t shown = 0xff, todo = 0, status, i;

    MCUSR = 0;
    wdt_disable();
    if (!board_init()) halt(1);
    timer_init();
    display_init();
    board_leds_init();
    button_init();
    alloc_session(&session);
    usb_init();
    fuse_check();
    for (i = 0; i < sizeof io; i++) ((uint8_t *)io)[i] = 0;
    usb_host_init(feedback_resend(0));
    {
        pad_battery *b = battery_resend(0);
        set_console_type(load_console(), b);
    }
    gpc_init(feedback_resend(0));
    load_gpc_slot(load_last_slot());
    load_options();
    load_led_settings();
    load_idle_minutes();
    leds_to_porte(feedback_resend(0));
    ctrl_button = load_ctrl_button();
    ctrl_button_down = 0;
    xb1_sequence = 0;
    sei();
    wdt_enable(WDTO_500MS);

    for (;; ({ wdt_reset(); })) {
        if (!todo) todo = process_pc_command();
        status = link_status();
        status |= get_pad_status();
        status |= pc_status();
        if (status != shown) { show_status(status); shown = status; }
        handle_button(shown);
        if (todo == DO_PC_CONTROLS) { out = gpc_outputs(); build_console_report(out); todo = 0; }
        else if (todo == DO_NEW_SETTINGS) {
            feedback *f = feedback_resend(0);
            f->led_changed = 1;
            leds_to_porte(f);
            ctrl_button = load_ctrl_button();
            todo = 0;
        }
        elapsed = ticks_since(TCNT1, last);
        if (loop_ticks == UNKNOWN) loop_ticks = elapsed;
        if (elapsed < (int32_t)period_offset + PERIOD) continue;
        last = TCNT1;
        read_controller(io, last);
        handle_ctrl_button(io);
        if (!(shown & PC_HOLD)) {
            period_offset = 0;
            out = gpc_runtime_step(io, last, elapsed);
            build_console_report(out);
        } else if (!todo) todo = DO_INPUT_OUTPUT;
        if (todo && pc_send_input(loop_ticks, shown, io) && todo == DO_INPUT_OUTPUT) pc_send_output(out);
        loop_ticks = UNKNOWN;
        todo = 0;
    }
}
