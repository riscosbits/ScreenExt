; The paired desktop modes use one page. r4 is the proposed virtual height.
; r0 = bits per pixel, r1 = physical width, r2 = physical height, r9 = ExtraBytes.
ScreenTwoCapVirtualHeight
        CMP     r0, #32
        CMPEQ   r9, r1, LSL #2
        MOVNE   pc, lr
        STMFD   sp!, {lr}
        BL      ScreenTwoModeSize
        MOVEQ   r4, r2
        LDMFD   sp!, {pc}

; Z indicates a supported viewport geometry. Preserve the arguments.
ScreenTwoModeSize
        STMFD   sp!, {r3-r5,lr}
        ADR     r3,ScreenTwoModes
10
        LDMIA   r3!,{r4,r5}
        CMP     r4,#0
        BEQ     %FT20
        CMP     r1,r4
        CMPEQ   r2,r5
        LDMEQFD sp!, {r3-r5,pc}
        B       %BT10
20
        CMP     r4,#1
        LDMFD   sp!, {r3-r5,pc}
ScreenTwoModes
        DCD     1920,1080,1440,900,1280,1024,1280,720,1024,768,1920,1200,2048,1152,0,0
        LTORG
