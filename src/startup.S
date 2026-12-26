; Start code and flash tables of the linked reconstruction of CronusMAX PLUS v1.24. The vectors, the start code and the
; position of the tables follow the original (0x0000-0x1524, 0x1524-0x1562). The tables themselves (descriptors,
; VID/PID lists, animations, packets) are taken from the decoded image, they are not part of this source.
#include "version.h"
#include <avr/io.h>

    .section .boot, "ax", @progbits
    jmp reset
    jmp unused                  ; INT0
    jmp usb_host_vector         ; INT1, ISP1161 host
    jmp console_vector          ; INT2, ISP1161 device
    .rept 3
    jmp unused
    .endr
    jmp button_vector           ; INT6
    .rept 2
    jmp unused
    .endr
    jmp USB_GEN_vect
    jmp USB_COM_vect
    .rept 20
    jmp unused
    .endr
    jmp animation_vector        ; TIMER3_COMPA
    .rept 5
    jmp unused
    .endr
tables:
    .incbin FIRMWARE, 0x98, 0x1524 - 0x98

reset:
    clr r1
    out _SFR_IO_ADDR(SREG), r1
    ldi r28, lo8(0x20ff)
    ldi r29, hi8(0x20ff)
    out _SFR_IO_ADDR(SPH), r29
    out _SFR_IO_ADDR(SPL), r28
    ldi r26, lo8(0x0100)
    ldi r27, hi8(0x0100)
    ldi r30, lo8(initial)
    ldi r31, hi8(initial)
1:  lpm r0, Z+
    st X+, r0
    cpi r26, 0x0a
    brne 1b
    ldi r18, hi8(0x17cd)
2:  st X+, r1
    cpi r26, lo8(0x17cd)
    cpc r27, r18
    brne 2b
    call firmware_main
unused:
    jmp 0
initial:                        ; heap limits; 0x0106-0x0109: suspend_count, crc_throttle, blink_led, segments_off
    .byte 0, 0, 0xcd, 0x17, 0x20, 0, 0xff, 1, 0xff, 0xff

; Saves the registers that a C function may change and calls it
    .macro isr name, function
\name:
    push r1
    push r0
    in r0, _SFR_IO_ADDR(SREG)
    push r0
    clr r1
    in r0, _SFR_IO_ADDR(RAMPZ)
    push r0
    .irp r, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 30, 31
    push r\r
    .endr
    call \function
    .irp r, 31, 30, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18
    pop r\r
    .endr
    pop r0
    out _SFR_IO_ADDR(RAMPZ), r0
    pop r0
    out _SFR_IO_ADDR(SREG), r0
    pop r0
    pop r1
    reti
    .endm
    isr usb_host_vector, usb_host_isr
    isr console_vector, console_isr
    isr button_vector, button_isr
    isr animation_vector, animation_isr
