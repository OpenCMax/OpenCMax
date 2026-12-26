; Hooks of OpenCMax in the unused end of the v1.24 image (0x11550): recognise a DualSense and give it the fixed
; DualShock 4 v2 configuration descriptor from v1.24 (HID on endpoints 0x84 and 0x03).
ptd = 0x0218                    ; ep[1].reply
desc = 0x049d
pad_vid = 0x04fc
pad_pid = 0x1d02
    .text
is_dualsense:                   ; Z set = yes; changes r26, r27
    lds r26, pad_pid
    lds r27, pad_pid + 1
is_pid:                         ; the same for the PID in r27:r26
    cpi r26, 0xf2
    brne 3f
    cpi r27, 0x0d
    rjmp 4f
3:  cpi r26, 0xe6
    brne 1f
    cpi r27, 0x0c
4:  brne 1f
    lds r26, pad_vid
    cpi r26, 0x4c
    brne 1f
    lds r26, pad_vid + 1
    cpi r26, 0x05
1:  ret
hook_type:                      ; pad_type_by_vid_pid(pid r25:r24)
    movw r26, r24
    rcall is_pid
    breq 1f
    jmp 0x771e
1:  ldi r24, 7                  ; PAD_PS4
    ret
hook_config:                    ; instead of lds r24, desc + 2: 0xe1 selects the fixed descriptor
    lds r24, desc + 2
    rcall is_dualsense
    brne 1f
    ldi r24, 0xe1
1:  ret
hook_output:                    ; ps4_send_output()
    rcall is_dualsense
    breq 1f
    jmp 0x9bf2
1:  ldi r24, 1                  ; as if sent
    ret
