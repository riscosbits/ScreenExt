        AREA    |C$$code|, CODE, READONLY
        EXPORT  ss_dma_copy

; Copy between a C buffer and the PCI module's supervisor-only DMA area.
; r0 = destination, r1 = source, r2 = byte count. Use no stack while in SVC.
ss_dma_copy
        CMP     r2, #0
        MOVEQ   pc, lr
        MRS     r3, CPSR
        AND     r12, r3, #&1F
        CMP     r12, #&10
        SWIEQ   &16                     ; OS_EnterOS from user mode
        ORR     r12, r0, r1
        TST     r12, #3
        BNE     CopyByte
        CMP     r2, #4
        BLO     CopyTail
CopyWord
        LDR     r12, [r1], #4
        STR     r12, [r0], #4
        SUB     r2, r2, #4
        CMP     r2, #4
        BHS     CopyWord
CopyTail
        TEQ     r2, #0
        BEQ     Finish
CopyByte
        LDRB    r12, [r1], #1
        STRB    r12, [r0], #1
        SUBS    r2, r2, #1
        BNE     CopyByte
Finish
        MSR     CPSR_c, r3
        MOV     pc, lr
        EXPORT  ss_framebuffer_equal
        EXPORT  ss_framebuffer_copy

; Read an aligned framebuffer in 32-byte blocks. The callers check that
; the width and every band transfer are multiples of 32 bytes.
ss_framebuffer_equal
        STMFD   sp!, {r4-r11, lr}
BandCompare
        LDMIA   r0!, {r4-r11}
        LDR     r12, [r1], #4
        CMP     r4, r12
        LDR     r12, [r1], #4
        CMPEQ   r5, r12
        LDR     r12, [r1], #4
        CMPEQ   r6, r12
        LDR     r12, [r1], #4
        CMPEQ   r7, r12
        LDR     r12, [r1], #4
        CMPEQ   r8, r12
        LDR     r12, [r1], #4
        CMPEQ   r9, r12
        LDR     r12, [r1], #4
        CMPEQ   r10, r12
        LDR     r12, [r1], #4
        CMPEQ   r11, r12
        BNE     BandDifferent
        SUBS    r2, r2, #32
        BNE     BandCompare
        MOV     r0, #1
        LDMFD   sp!, {r4-r11, pc}

BandDifferent
        MOV     r0, #0
        LDMFD   sp!, {r4-r11, pc}

ss_framebuffer_copy
        STMFD   sp!, {r4-r11, lr}
BandCopy
        LDMIA   r1!, {r4-r11}
        STMIA   r0!, {r4-r11}
        SUBS    r2, r2, #32
        BNE     BandCopy
        LDMFD   sp!, {r4-r11, pc}

        END
