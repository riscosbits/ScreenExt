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
