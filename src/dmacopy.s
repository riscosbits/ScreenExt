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
        END
