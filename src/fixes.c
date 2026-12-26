/* OpenCMax: corrections of errors of v1.24, besides those in dualsense.c. Compiled into the
 * reconstruction and into the code added to the image, like dualsense.c: must not own RAM. */
#include "version.h"
#include <stdint.h>

#if FIRMWARE_VERSION >= 150
typedef struct { uint8_t type, code; uint16_t value, index, length; } usb_setup;
extern uint8_t host_state;                                               /* @0x012e */
extern uint8_t address;                                                  /* @0x04f6 */
extern uint8_t hub_other;                                                /* @0x04f4, unused in v1.24, cleared in state 0 */
extern uint8_t control_max_packet;                                       /* @0x0208, ep[0].max_packet */
extern uint16_t pad_vid;                                                 /* @0x04fc, of the device found last */
extern usb_setup req;                                                    /* @0x1d30 */
extern struct {                                                          /* @0x1d38, see usb_host.c */
    uint8_t present, ports, individual_power, port, dev_port[2], dev_type[2], fwd[8], buf[64];
    uint16_t dev_vid, dev_pid;
    uint8_t dev_class[3], max_packet, dev_max_packet[2], auth_device, retries, rounds;
} hub;
_Static_assert(__builtin_offsetof(__typeof__(hub), rounds) == 0x1d94 - 0x1d38, "unused byte of v1.24, cleared in state 0x14");
int8_t usb_host_control(uint16_t setup_flash, const void *setup, uint16_t flash, void *ram, uint8_t len);      /* 0x79fa */

/* The device found last can not sign for a console: a DualSense or a Bluetooth dongle */
static uint8_t cannot_sign(void) {
    return hub.dev_class[0] == 0xe0 || (pad_vid == 0x054c && IS_DUALSENSE_PID(hub.dev_pid));
}

/* State 0x15 of the host: next port of the hub, from the last to the first. The first device found gets the address of
 * the one that signs, the second one is the controller. v1.24 starts all over when only one device has been found, for
 * ever; it has the code to use that device, but nothing jumps to it (0x8b24). Now
 * - a device that can not sign is switched off and put aside (hub_other) until the one that signs has been found, as a
 *   DualShock 4 may start later than the other device or be in a lower port;
 * - the ports are searched three times more, then the only device is used. */
void hub_next_port(void) {
    if (hub.dev_type[0] && hub.port == hub.dev_port[0]) {                /* just found */
        if (hub_other == hub.port) goto single;
        if (hub_other) { hub.port = hub_other; host_state = 0x16; return; }
        if (cannot_sign()) {
            int8_t r;
            address = 0x10;
            control_max_packet = hub.max_packet;
            req.type = 0x23; req.code = 1; req.value = 1; req.index = hub.port; req.length = 0;    /* clear PORT_ENABLE */
            r = usb_host_control(0, &req, 0, 0, 0);
            if (r < 0) host_state = 0;
            if (r <= 0) return;
            hub_other = hub.port;
            hub.dev_type[0] = hub.dev_port[0] = 0;
        }
    }
    for (;;) {
        while (--hub.port)
            if (hub.port != hub.dev_port[0] && (hub.dev_type[0] || hub.port != hub_other)) { host_state = 0x16; return; }
        if (!hub.dev_type[0] && (!hub_other || hub.rounds > 3)) { host_state = 0; return; }
        if (hub.rounds >= 3) break;
        hub.rounds++;
        hub.port = hub.ports + 1;
    }
    if (!hub.dev_type[0]) { hub.rounds = 4; hub.port = hub_other; host_state = 0x16; return; }     /* nobody signs */
single:
    hub.port = hub.dev_port[0];
    hub.present = 0;
    host_state = 0x22;
}

/* ---- OpenCMax uses white as the default colour for the first controller. -------- */

typedef struct {
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;
extern feedback feedback_state;                                          /* @0x01e2 */
extern uint8_t led_mode, led_brightness;
uint8_t usb_host_queue(uint8_t n, uint16_t flash, const void *ram, uint8_t len);               /* 0x77b4 */
uint32_t crc32(const void *p, uint16_t len);                             /* 0x10cf0 */
void board_leds(uint8_t red, uint8_t green, uint8_t blue);               /* 0x1b10 */

void default_white(uint8_t *rgb) {                                       /* light bar; a colour set by a script stays */
    const feedback *f = &feedback_state;
    if (f->led[0] && !f->led[1] && !f->led[2] && !f->led[3] && !f->led_override) rgb[0] = rgb[1] = rgb[2] = led_brightness;
}
uint8_t white_usb_queue(uint8_t n, uint16_t flash, uint8_t *ram, uint8_t len) {                /* in ps4_send_output() */
    default_white(ram + 6);
    return usb_host_queue(n, flash, ram, len);
}
uint32_t white_bt_crc(uint8_t *p, uint16_t len) { default_white(p + 9); return crc32(p, len); }        /* in bt_ps4_output() */
void white_board_leds(uint8_t red, uint8_t green, uint8_t blue) {        /* in leds_to_porte(), LED of the device */
    if (blue && !red && !green && !(led_mode & 0x80 && feedback_state.led_override)) red = green = 1;
    board_leds(red, green, blue);
}
#endif
