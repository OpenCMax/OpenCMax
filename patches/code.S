; Code of OpenCMax at 0x11c00, together with src/dualsense.c and src/fixes.c: calls from places in the middle of v1.24
; functions, each instead of one lds instruction. The list of places is PATCHES in tools/build.py.
    .text
    .global hook_bt_event, hook_bt_input
hook_bt_event:                  ; 0xca68, lds r28, 0x0218: an HCI event has arrived
    lds r24, 0x0218
    lds r25, 0x0219
    call dualsense_bt_event
    lds r28, 0x0218
    ret
hook_bt_input:                  ; 0xbf04, lds r24, 0x04fa: a packet of the interrupt channel
    call dualsense_bt_input
    lds r24, 0x04fa
    ret

    .global hook_hub, hook_input_c
hook_input_c:                   ; 0x9d9e, lds r30, 0x0218: a report has arrived on USB
    lds r24, 0x0218
    lds r25, 0x0219
    call dualsense_usb_input
    lds r30, 0x0218
    ret
hook_hub:                       ; instead of lds r24, 0x1d38 (hub.present) where a request of the console is handled:
    lds r24, 0x0158             ; 0 for a PS3, which signs nothing, and unless the pad behind the hub is running (state
    cpi r24, 1                  ; 11) or a request is on its way (0x26-0x29). v1.24 disturbed the search for devices and
    breq 2f                     ; used a hub that was already unplugged.
    lds r24, 0x012e
    cpi r24, 11
    breq 1f
    subi r24, 0x26
    cpi r24, 4
    brcc 2f
1:  lds r24, 0x1d38
    ret
2:  ldi r24, 0
    ret
