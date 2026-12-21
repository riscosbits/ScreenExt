; Z indicates that the desktop spans both lab viewports. Preserve input registers.
ScreenTwoUseSoftwarePointer
        STMFD   sp!, {r1-r3,lr}
        LDR     r1, mbxres
        LDR     r3, mbxvres
        CMP     r3, r1, LSL #1
        LDREQ   r3, mbpitch
        CMPEQ   r3, r1, LSL #3
        LDREQ   r2, mbyres
        BLEQ    ScreenTwoModeSize
        LDMFD   sp!, {r1-r3,pc}
        LTORG

; Translate the logical cursor image to HDMI0 pixels in a wide ScreenExt mode.
; Preserve r0-r1, r3 and the return address. V means that the sprite must
; use the software pointer, including when it could straddle the join.
ScreenTwoPrimaryPointerX ROUT
        STMFD   sp!, {r3,lr}
        BL      ScreenTwoUseSoftwarePointer
        BNE     %FT80
        LDR     r3,mbxoff
        CMP     r3,#0
        BNE     %FT10
        ; HDMI0 on the left. The right-hand edge of the image must fit.
        LDR     r3,mbxres
        SUB     r3,r3,#32
        CMP     r2,r3
        BGT     %FT90
        B       %FT80
10
        ; HDMI0 on the right. The left edge must be inside its viewport.
        SUB     r2,r2,r3
        CMP     r2,#0
        BLT     %FT90
        LDR     r3,mbxres
        CMP     r2,r3
        BGE     %FT90
80
        MRS     r3,CPSR
        BIC     r3,r3,#&10000000
        MSR     CPSR_f,r3
        LDMFD   sp!, {r3,pc}
90
        MRS     r3,CPSR
        ORR     r3,r3,#&10000000
        MSR     CPSR_f,r3
        LDMFD   sp!, {r3,pc}
        LTORG
