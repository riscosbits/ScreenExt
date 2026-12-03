; R2=0 captures into the driver buffer and R2=2 checks support. R2=3 captures
; straight into a locked DispmanX image at the VideoCore bus address in R3.
; R2=4 checks the direct path. R2=5 checks the canvas in R3 (height:width).
; Source, dimensions and strides come from the verified desktop mode.
ScreenExtRenderCode * &53455854
ScreenExtMaxBytes   * 2048*4*1152 ; Largest viewport accepted by ScreenTwoModeSize.

ScreenExtCapture ROUT
        TEQ     r2,#0
        TEQNE   r2,#2
        TEQNE   r2,#3
        TEQNE   r2,#4
        TEQNE   r2,#5
        BNE     ScreenExtCaptureDone
        BL      ScreenTwoUseSoftwarePointer
        BNE     ScreenExtCaptureDone
        LDR     r0,mbbpp
        CMP     r0,#32
        BNE     ScreenExtCaptureDone
        LDR     r0,mbyoff
        CMP     r0,#0
        LDREQ   r0,mbyvres
        LDREQ   r1,mbyres
        CMPEQ   r0,r1
        BNE     ScreenExtCaptureDone
        LDR     r0,mbxoff
        CMP     r0,#0
        LDRNE   r1,mbxres
        CMPNE   r0,r1
        BNE     ScreenExtCaptureDone
        LDR     r0,mbpitch
        LDR     r1,mbyres
        MUL     r0,r1,r0
        LDR     r1,mbscrsz
        CMP     r1,r0
        BLO     ScreenExtCaptureDone
        LDR     r1,=&40000000
        SUB     r1,r1,r0
        LDR     r0,vdu_init
        CMP     r0,#0
        BEQ     ScreenExtCaptureDone
        CMP     r0,r1
        BHI     ScreenExtCaptureDone
        LDR     r0,DMA_Chan
        CMP     r0,#0
        BEQ     ScreenExtCaptureDone
        CMP     r2,#5
        BNE     %FT01
        LDR     r0,mbyres
        LDR     r1,mbxres
        ORR     r0,r1,r0,LSL #16
        CMP     r0,r3
        MOVEQ   r4,#0
        B       ScreenExtCaptureDone
01
        CMP     r2,#4
        BNE     %FT03
        LDR     r0,ScreenExtGPUStart
        CMP     r0,#0
        MOVNE   r4,#0
        B       ScreenExtCaptureDone
03
        CMP     r2,#2
        BNE     %FT04
        LDR     r0,mbxres
        CMP     r0,#1920
        LDREQ   r0,mbyres
        LDREQ   r1,=1080
        CMPEQ   r0,r1
        MOVEQ   r4,#0
        B       ScreenExtCaptureDone

04
        Push    "r5-r10"
        CMP     r2,#3
        BNE     %FT05
        ; This path is limited to an aligned, complete image in VideoCore RAM
        ; outside the live desktop's framebuffer on the Pi 4 alias.
        LDR     r8,DMA_Offset
        CMP     r8,#&C0000000
        BNE     %FT90
        TST     r3,#63
        BNE     %FT90
        CMP     r3,r8
        BLO     %FT90
        SUB     r0,r3,r8
        LDR     r1,ScreenExtGPUStart
        CMP     r0,r1
        BLO     %FT90
        LDR     r2,mbpitch
        LDR     r1,mbyres
        MUL     r2,r1,r2
        MOV     r2,r2,LSR #1
        ADD     r1,r0,r2
        LDR     r5,ScreenExtGPUEnd
        CMP     r1,r5
        BHI     %FT90
        LDR     r5,vdu_init
        CMP     r1,r5
        BLS     %FT06
        ADD     r5,r5,r2,LSL #1
        CMP     r0,r5
        BLO     %FT90
06
        MOV     r4,r3
        B       %FT12
05
        LDR     r0, ScreenExtBuffer
        CMP     r0,#0
        BNE     %FT10
        LDR     r0, =ScreenExtMaxBytes
        MOV     r1,#4096
        MOV     r2,#0
        SWI     XPCI_RAMAlloc
        BVS     %FT90
        LDR     r2,=&40000000-ScreenExtMaxBytes
        CMP     r1,r2
        BLS     %FT08
        SWI     XPCI_RAMFree
        B       %FT90
08
        STR     r0, ScreenExtBuffer
        STR     r1, ScreenExtBufferPhys
10
        LDR     r8,DMA_Offset
        LDR     r4,ScreenExtBufferPhys
        ADD     r4,r4,r8
12
        LDR     r9,DMA_Chan
        ; The BCMVideo copy engine and its control block belong to the driver.
        ; Wait for any graphics rectangle before reusing either.
        BL      ScreenExtWaitDMA
        BNE     %FT90
        LDR     r3,vdu_init
        ADD     r3,r3,r8
        LDR     r6,mbpitch
        MOV     r6,r6,LSR #1          ; skip the other viewport in the source
        LDR     r0,mbxoff
        CMP     r0,#0
        ADDEQ   r3,r3,r6
        LDR     r5,mbyres
        SUB     r5,r5,#1
        ORR     r5,r6,r5,LSL #16
        MOV     r7,#0
        LDR     r1,=DMA_TI_TDMODE+DMA_TI_SRC_INC+DMA_TI_DEST_INC+DMA_TI_SRC_WIDTH+DMA_TI_DEST_WIDTH
        LDRB    r0,DMA_BurstLength
        ORR     r1,r1,r0,LSL #DMA_TI_BURST_LENGTH_SHIFT
        LDR     r0,DMA_CB
        STMIA   r0,{r1,r3-r7}
        LDR     r0,DMA_CB_phy
        ADD     r0,r0,r8
        DoMemBarrier lr
        MOV     r2,#DMA_CS_RESET
        STR     r2,[r9,#DMACH_CS]
        MOV     r10,#&100000
20
        LDR     r2,[r9,#DMACH_CS]
        TST     r2,#DMA_CS_RESET
        BEQ     %FT30
        SUBS    r10,r10,#1
        BNE     %BT20
        B       %FT90
30
        STR     r0,[r9,#DMACH_CONBLK_AD]
        LDR     r0,=DMA_CS_WAIT_FOR_OUTSTANDING_WRITES+(4<<DMA_CS_PRIORITY_SHIFT)+(7<<DMA_CS_PANIC_PRIORITY_SHIFT)+DMA_CS_ACTIVE
        STR     r0,[r9,#DMACH_CS]
        DoMemBarrier lr
        BL      ScreenExtWaitDMA
        BNE     %FT90
        TST     r0,#DMA_CS_ERROR
        BNE     %FT90
        DoMemBarrier lr
        LDR     r0,ScreenExtBuffer
        STR     r0,[sp,#24+12]         ; saved R3 in GV_Render's frame
        MOV     r4,#0
        Pull    "r5-r10"
        B       ScreenExtCaptureDone
90
        LDRB    r4,GVinstance
        MOV     r4,r4,LSL #24
        ORR     r4,r4,#GraphicsV_Render
        Pull    "r5-r10"
        B       ScreenExtCaptureDone

ScreenExtCaptureDone
        CLRV
        Pull    "r0-r3,pc"

; Use the right-hand part of the primary framebuffer for HDMI0 only in a
; validated paired mode. The offset travels in the driver's mode packet.
ScreenExtModeOffset ROUT
        Push    "r0-r4,lr"
        LDR     r0,mbbpp
        CMP     r0,#32
        BNE     %FT90
        LDR     r1,mbxres
        LDR     r0,mbxvres
        CMP     r0,r1,LSL #1
        BNE     %FT90
        LDR     r2,mbyres
        BL      ScreenTwoModeSize
        BNE     %FT90
        SUB     sp,sp,#4
        ADR     r0,ScreenExtLeftVar
        MOV     r1,sp
        MOV     r2,#4
        MOV     r3,#0
        MOV     r4,#3
        SWI     XOS_ReadVarVal
        LDRB    r0,[sp]
        ADD     sp,sp,#4
        BVS     %FT90
        CMP     r2,#1
        CMPEQ   r0,#"1"
        LDREQ   r0,mbxres
        STREQ   r0,mbxoff
        LDREQ   r3,[sp,#12]
        STREQ   r0,[r3,#vxoff-tagb]
90
        CLRV
        Pull    "r0-r4,pc"
ScreenExtLeftVar DCB "ScreenTwo$SecondaryLeft",0
        ALIGN

; Bound the wait even if the display DMA engine stops responding. Reset only
; the channel already owned by BCMVideo and leave the request unclaimed.
ScreenExtWaitDMA
        MOV     r10,#&100000
10
        LDR     r0,[r9,#DMACH_CS]
        TST     r0,#DMA_CS_ACTIVE
        MOVEQ   pc,lr
        SUBS    r10,r10,#1
        BNE     %BT10
        MOV     r0,#DMA_CS_RESET
        STR     r0,[r9,#DMACH_CS]
        CMP     r10,#1
        MOV     pc,lr
        LTORG
