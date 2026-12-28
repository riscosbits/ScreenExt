"""Stage the pinned ROOL WindowManager and a primary-viewport experiment."""

from pathlib import Path
import argparse
import shutil

lab = Path(__file__).resolve().parent
root = lab.parent / "vendor" / "ROOL" / "RiscOS"
source = root / "Sources"
hostfs = lab.parent / "build" / "hostfs"
global_headers = source / "Programmer" / "HdrSrc" / "hdr"


def replace_once(path, old, new):
    data = path.read_bytes()
    ending = b"\r\n" if b"\r\n" in data else b"\n"
    before = old.encode("ascii").replace(b"\n", ending)
    after = new.encode("ascii").replace(b"\n", ending)
    if data.count(before) != 1:
        raise RuntimeError(f"Unexpected upstream source at {path}")
    # Both module generators patch staged assembly, never the vendor tree.
    notice = b"; Modified by the ScreenExt project for dual-display support." + ending
    changed = data.replace(before, after, 1)
    path.write_bytes(changed if changed.startswith(notice) else notice + changed)


def apply_viewport(wimp):
    replace_once(wimp / "VersionASM",
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026)"',
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo lab"')
    main = wimp / "s" / "Wimp01"
    replace_once(main, "ncolour         #       4\n",
                 "ncolour         #       4\nprimaryviewport #       4               ; right edge in OS units, or zero\n")
    replace_once(main, "        BVS     leavereadvduvars2       ; return if errors\n",
                 "        BVS     leavereadvduvars2       ; return if errors\n"
                 "        BL      readprimaryviewport\n")
    replace_once(main, "\nreadvduvars\n", """
; Read an opt-in primary edge. The Wimp still tiles the full VDU area.
readprimaryviewport
        Push    "R0-R4,LR"
        SUB     sp,sp,#16
        MOV     R0,#0
        STR     R0,primaryviewport
        ADR     R0,primaryviewport_var
        MOV     R1,sp
        MOV     R2,#15
        MOV     R3,#0
        MOV     R4,#3
        SWI     XOS_ReadVarVal
        BVS     %FT90
        CMP     R2,#0
        BLE     %FT90
        CMP     R2,#15
        BHI     %FT90
        MOV     R0,#0
        STRB    R0,[sp,R2]
        MOV     R0,#10
        MOV     R1,sp
        SWI     XOS_ReadUnsigned
        BVS     %FT90
        LDR     R3,log2px
        MOV     R2,R2,LSR R3
        MOV     R2,R2,LSL R3
        CMP     R2,#256
        BLO     %FT90
        LDR     R3,scrx1
        CMP     R2,R3
        STRLO   R2,primaryviewport
90
        CLRV
        ADD     sp,sp,#16
        Pull    "R0-R4,PC"
primaryviewport_var
        DCB     "ScreenTwo$PrimaryWidth",0
        ALIGN

readvduvars
""")
    replace_once(wimp / "s" / "Iconbar",
                 "        LDMIA   R14,{cx0,cy0,cx1,cy1}           ; always open iconbar at bottom\n",
                 "        LDMIA   R14,{cx0,cy0,cx1,cy1}           ; always open iconbar at bottom\n"
                 "        LDR     R14,primaryviewport\n"
                 "        TEQ     R14,#0\n"
                 "        MOVNE   cx1,R14\n")
    replace_once(wimp / "s" / "Wimp07",
                 "        MOV     x0,x0,LSR #1            ; half screen width in OS units\n",
                 "        LDR     R14,primaryviewport\n"
                 "        TEQ     R14,#0\n"
                 "        MOVNE   x0,R14\n"
                 "        MOV     x0,x0,LSR #1            ; half primary screen width in OS units\n")


def apply_menu_viewports(wimp):
    replace_once(wimp / "VersionASM",
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo lab"',
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo lab menus"')
    main = wimp / "s" / "Wimp01"
    replace_once(main, "primaryviewport #       4               ; right edge in OS units, or zero\n",
                 "primaryviewport #       4               ; right edge in OS units, or zero\n"
                 "s2menu_secondary #      4               ; root menu is on the second viewport\n"
                 "s2menu_openblock #       4               ; scope bounds to this OpenWindow block\n")
    menus = wimp / "s" / "Wimp05"
    replace_once(menus, "05\n        MOV     R14,#nullptr            ; open at top\n",
                 "05\n"
                 "        LDR     R0,[sp,#4]              ; original X, before the menu offsets\n"
                 "        BL      s2_choose_menu_viewport\n"
                 "        MOV     R14,#nullptr            ; open at top\n")
    replace_once(menus, "        BLVC    int_open_window\n"
                 '        Pull    "R3"                    ; R3 = window handle (for setmenucaret)\n',
                 "        STRVC   userblk,s2menu_openblock\n"
                 "        BLVC    int_open_window\n"
                 "        MOV     R14,#0                  ; preserve V and any returned error\n"
                 "        STR     R14,s2menu_openblock\n"
                 '        Pull    "R3"                    ; R3 = window handle (for setmenucaret)\n')
    replace_once(menus, "        [       outlinefont\nfixupmenuwidth TraceL menuw\n", """
; Pick the root menu's monitor from the requested anchor. Submenus inherit
; the root's monitor, even if their requested position has crossed the seam.
s2_choose_menu_viewport
        EntryS  "R1"
        LDR     R1,menuSP
        CMP     R1,#0
        EXITS   GE
        LDR     R1,primaryviewport
        CMP     R0,R1
        MOVLT   R0,#0
        MOVGE   R0,#1
        STR     R0,s2menu_secondary
        EXITS

        [       outlinefont
fixupmenuwidth TraceL menuw
""")
    windows = wimp / "s" / "Wimp02"
    replace_once(windows,
                 "        STR     R0,menus_temporary      ; there aren't any!\n",
                 "        STR     R0,menus_temporary      ; there aren't any!\n"
                 "        STR     R0,s2menu_secondary\n"
                 "        STR     R0,s2menu_openblock\n")
    replace_once(windows,
                 "        BL      getparentbounds         ; out: cx0,cy0,cx1,cy1 = bounds of parent or screen\n",
                 "        BL      getparentbounds         ; out: cx0,cy0,cx1,cy1 = bounds of parent or screen\n"
                 "\n"
                 "        LDR     R14,s2menu_openblock\n"
                 "        TEQ     userblk,R14\n"
                 "        LDREQ   R14,newparent\n"
                 "        CMPEQ   R14,#nullptr\n"
                 "        BNE     s2_menu_bounds_done\n"
                 "        LDR     R14,primaryviewport\n"
                 "        TEQ     R14,#0\n"
                 "        BEQ     s2_menu_bounds_done\n"
                 '        Push    "R1"\n'
                 "        LDR     R1,s2menu_secondary\n"
                 "        TEQ     R1,#0\n"
                 "        MOVEQ   cx1,R14                 ; clip actual outer box to primary monitor\n"
                 "        MOVNE   cx0,R14                 ; or to secondary monitor\n"
                 '        Pull    "R1"\n'
                 "s2_menu_bounds_done\n")


def apply_left_layout(wimp, desktop=False):
    version = "lab desktop backdrop" if desktop else "lab"
    replace_once(wimp / "VersionASM",
                 f'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo {version}"',
                 f'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo {version} left layout"')
    main = wimp / "s" / "Wimp01"
    replace_once(main, "primaryviewport #       4               ; right edge in OS units, or zero\n",
                 "primaryviewport #       4               ; primary width in OS units, or zero\n"
                 "primaryviewportleft #   4               ; primary left edge in OS units\n")
    replace_once(main, "        STR     R0,primaryviewport\n",
                 "        STR     R0,primaryviewport\n"
                 "        STR     R0,primaryviewportleft\n")
    replace_once(main, "        STRLO   R2,primaryviewport\n90\n        CLRV\n", """        BHS     %FT90
        STR     R2,primaryviewport
        ADR     R0,primaryviewport_side
        MOV     R1,sp
        MOV     R2,#15
        MOV     R3,#0
        MOV     R4,#3
        SWI     XOS_ReadVarVal
        BVS     %FT90
        CMP     R2,#1
        BNE     %FT90
        LDRB    R0,[sp]
        CMP     R0,#"1"
        LDREQ   R2,primaryviewport
        LDREQ   R3,scrx1
        SUBEQ   R3,R3,R2
        STREQ   R3,primaryviewportleft
90
        CLRV
""")
    replace_once(main, '        DCB     "ScreenTwo$PrimaryWidth",0\n        ALIGN\n',
                 '        DCB     "ScreenTwo$PrimaryWidth",0\n        ALIGN\n'
                 'primaryviewport_side\n        DCB     "ScreenTwo$SecondaryLeft",0\n        ALIGN\n')
    replace_once(wimp / "s" / "Iconbar", "        MOVNE   cx1,R14\n",
                 "        LDRNE   cx0,primaryviewportleft\n"
                 "        ADDNE   cx1,cx0,R14\n")
    replace_once(wimp / "s" / "Wimp07",
                 "        MOVNE   x0,R14\n"
                 "        MOV     x0,x0,LSR #1            ; half primary screen width in OS units\n",
                 "        MOVEQ   x0,x0,LSR #1\n"
                 "        LDRNE   x0,primaryviewportleft\n"
                 "        ADDNE   x0,x0,R14,LSR #1        ; centre of primary viewport in OS units\n")
    if desktop:
        replace_once(wimp / "s" / "Wimp02", '        MOV     cx1,R14\n        Push    "R0"\n',
                     '        LDR     cx0,primaryviewportleft\n        ADD     cx1,cx0,R14\n        Push    "R0"\n')
        replace_once(wimp / "s" / "Wimp02", "        MOV     R14,#0\n        ADD     cx0,R14,R1,ASR #1\n",
                     "        LDR     R14,primaryviewportleft\n        ADD     cx0,R14,R1,ASR #1\n")


def apply_iconbar_span(wimp):
    replace_once(wimp / "VersionASM", 'ScreenTwo lab desktop backdrop left layout"',
                 'ScreenTwo lab desktop backdrop left layout iconbar span Filer placement RB-000005 safe tiles pane cascade"')
    main = wimp / "s" / "Wimp01"
    replace_once(main, "primaryviewportleft #   4               ; primary left edge in OS units\n",
                 "primaryviewportleft #   4               ; primary left edge in OS units\n"
                 "s2spaniconbar    #       4               ; use the whole desktop for the iconbar\n")
    replace_once(main, "        STR     R0,primaryviewportleft\n",
                 "        STR     R0,primaryviewportleft\n        STR     R0,s2spaniconbar\n")
    replace_once(main, "        ADR     R0,primaryviewport_side\n", """        ADR     R0,s2spaniconbar_var
        MOV     R1,sp
        MOV     R2,#15
        MOV     R3,#0
        MOV     R4,#3
        SWI     XOS_ReadVarVal
        BVS     %FT80
        CMP     R2,#1
        LDREQB  R0,[sp]
        CMPEQ   R0,#"1"
        MOVEQ   R0,#1
        STREQ   R0,s2spaniconbar
80
        ADR     R0,primaryviewport_side
""")
    replace_once(main, '        DCB     "ScreenTwo$SecondaryLeft",0\n        ALIGN\n',
                 '        DCB     "ScreenTwo$SecondaryLeft",0\n        ALIGN\n'
                 's2spaniconbar_var\n        DCB     "ScreenTwo$SpanIconbar",0\n        ALIGN\n')
    replace_once(wimp / "s" / "Iconbar", "        LDR     R14,primaryviewport\n        TEQ     R14,#0\n",
                 "        LDR     R14,s2spaniconbar\n        TEQ     R14,#0\n"
                 "        LDREQ   R14,primaryviewport\n        MOVNE   R14,#0\n        TEQ     R14,#0\n")


def apply_impression_alerts(wimp):
    """Keep Computer Concepts ABI 2.86 alerts inside the primary viewport."""
    main = wimp / "s" / "Wimp01"
    replace_once(wimp / "VersionASM", 'safe tiles pane cascade"', 'safe tiles pane cascade ABI"')
    # Record the exact name while the Wimp owns it. TaskManager receives
    # the broadcast later, possibly after the document's first alert.
    replace_once(main, "task_datasize     #     0", """task_s2style      #     4
task_datasize     #     0""")
    windows = wimp / "s" / "Wimp02"
    initialise = "        STR     R14,[R2,#task_vfpcontext]\n"
    replace_once(windows, initialise, initialise + "        STR     R14,[R2,#task_s2style]\n")
    name = "        LDR     R0,[sp,#1*4]            ; send message including name\n"
    replace_once(windows, name, name + "        BL      s2_note_style\n")
    replace_once(main, "rotatecounter   #       4", """s2alertstate    #       4       ; 0 idle, 1 awaiting read, 2 answered, 3 repaint
s2alerttask     #       4
rotatecounter   #       4""")
    replace_once(main, "rlinks          #       4*maxrects", """s2alertmode     #       40      ; query-only selector, never used to set a mode
rlinks          #       4*maxrects""")
    replace_once(main, "        STR     R0,primaryviewportleft\n",
                 "        STR     R0,primaryviewportleft\n        BL      s2_alert_reset\n")
    replace_once(main, '        Debug   die,"Deregister resources"\n',
                 '        BL      s2_alert_reset\n        Debug   die,"Deregister resources"\n')
    # Insert after the last service, in increasing order. Also support the
    # legacy entry path for kernels that don't dispatch via ServiceTable.
    replace_once(main, "        DCD     0                               ; terminator\n\n        DCD     ServiceTable - Module_BaseAddr",
                 "        DCD     &8004F                          ; CC ABI alert start/end\n"
                 "        DCD     0                               ; terminator\n\n        DCD     ServiceTable - Module_BaseAddr")
    replace_once(main, "        TEQNE   R1, #Service_ModeFileChanged\n        MOVNE   PC, LR",
                 """        TEQNE   R1, #Service_ModeFileChanged
        BEQ     Service2
        Push    "R2"
        LDR     R2,s2_alert_service
        TEQ     R1,R2
        Pull    "R2"
        MOVNE   PC, LR
        B       Service2""")
    replace_once(main, "Service2\n        LDR     wsptr,[R12]\n",
                 """s2_alert_service DCD &8004F
Service2
        LDR     wsptr,[R12]
        Push    "R2"
        LDR     R2,s2_alert_service
        TEQ     R1,R2
        Pull    "R2"
        BEQ     s2_alert_notice
""")
    # Service entry runs outside a Wimp SWI. Leave the actual invalidation
    # until the next normal Wimp poll, with the rectangle lists available.
    replace_once(wimp / "s" / "Wimp03", '        MyEntry "Poll"\n',
                 '        MyEntry "Poll"\n        LDR     R14,s2alertstate\n'
                 '        CMP     R14,#0\n        BLNE    s2_alert_poll\n')
    replace_once(main, "\n        END\n", """
; ABI draws this dialog itself. On an extended screen answer precisely
; its first OS_Byte 135, after checking the calling task on each alert.
; The next read restores mouse bounds and must see the full screen.
s2_alert_notice ROUT
        EntryS  "R0-R9"
        CMP     wsptr,#0
        EXITS   EQ
        LDR     R2,primaryviewport
        CMP     R2,#0
        EXITS   EQ
        LDR     R3,s2alertstate
        CMP     R0,#1
        BEQ     %FT50
        CMP     R0,#0
        EXITS   NE
        CMP     R3,#1
        CMPNE   R3,#2
        EXITS   EQ
        LDR     R0,scrx1
        CMP     R0,R2,LSL #1
        EXITS   NE
        LDR     R0,taskhandle
        CMP     R0,#0
        EXITS   LE
        LDR     R1,[wsptr,R0]
        TST     R1,#task_unused
        EXITS   NE
        CMP     R1,#0
        EXITS   EQ
        LDR     R1,[R1,#task_s2style]
        CMP     R1,#1
        EXITS   NE
        ; Return a virtual width of twice the primary centre. Also
        ; preserve both eigen factors when the secondary is on the left.
        LDR     R0,primaryviewport
        LDR     R1,primaryviewportleft
        ADD     R1,R0,R1,LSL #1
        LDR     R6,log2px
        MOV     R1,R1,LSR R6
        LDR     R2,scry1
        LDR     R8,log2py
        MOV     R2,R2,LSR R8
        LDR     R3,log2bpp
        CMP     R3,#5
        EXITS   HI
        MOV     R0,#1
        MVN     R4,#0
        MOV     R5,#4
        MOV     R7,#5
        MVN     R9,#0
        ADRL    R14,s2alertmode
        STMIA   R14,{R0-R9}
        MOV     R0,#ByteV
        ADR     R1,s2_alert_byte
        BL      claim
        EXITS   VS
        LDR     R0,taskhandle
        STR     R0,s2alerttask
        MOV     R0,#1
        STR     R0,s2alertstate
        EXITS
50
        CMP     R3,#1
        CMPNE   R3,#2
        EXITS   NE
        BL      s2_alert_reset
        CMP     R3,#2
        MOVEQ   R0,#3
        STREQ   R0,s2alertstate
        EXITS
s2_note_style ROUT
        EntryS  "R0-R4"
        LDR     R4,taskhandle
        LDR     R4,[wsptr,R4]
        ADR     R1,s2_alert_name
        MOV     R3,#0
10
        LDRB    R2,[R1],#1
        LDRB    R14,[R0],#1
        CMP     R2,#0
        BEQ     %FT20
        CMP     R2,R14
        BEQ     %BT10
        B       %FT30
20
        CMP     R14,#32
        MOVLO   R3,#1
30
        STR     R3,[R4,#task_s2style]
        EXITS
s2_alert_name DCB "Impression Style",0
        ALIGN

; No nested SWIs or task lookups on ByteV. Pass everything else down
; the vector. Returning from the vector uses the kernel's stacked PC.
s2_alert_byte ROUT
        TEQ     R0,#135
        MOVNE   PC,LR
        Push    "R3,R4"
        LDR     R3,s2alertstate
        CMP     R3,#1
        LDREQ   R3,taskhandle
        LDREQ   R4,s2alerttask
        CMPEQ   R3,R4
        Pull    "R3,R4"
        MOVNE   PC,LR
        MOV     R1,#2
        STR     R1,s2alertstate
        MOV     R1,#0
        ADRL    R2,s2alertmode
        CMP     R1,#0
        Pull    "PC"

s2_alert_reset ROUT
        EntryS  "R0-R3"
        LDR     R0,s2alertstate
        MOV     R1,#0
        STR     R1,s2alertstate
        CMP     R0,#1
        CMPNE   R0,#2
        EXITS   NE
        MOV     R0,#ByteV
        ADR     R1,s2_alert_byte
        BL      release
        EXITS

s2_alert_poll ROUT
        EntryS  "R0-R11"
        ; A poll without an end notification also cancels the hook.
        LDR     R3,s2alertstate
        BL      s2_alert_reset
        CMP     R3,#2
        EXITS   LO
        LDR     R0,primaryviewport
        LDR     R1,primaryviewportleft
        ADD     R0,R1,R0,LSR #1
        LDR     R1,scry1
        MOV     R1,R1,LSR #1
        ; ABI's 800 x 500 OS unit rectangle plus border and rounding.
        SUB     cx0,R0,#440
        ADD     cx1,R0,#440
        SUB     cy0,R1,#288
        ADD     cy1,R1,#288
        BL      markinvalid_cx0cy0cx1cy1
        EXITS

        END
""")


def apply_desktop_placement(wimp):
    replace_once(wimp / "VersionASM",
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo lab menus"',
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo lab desktop backdrop"')
    replace_once(wimp / "s" / "Wimp01", "w_size          #       0       ; end of window data",
                 "w_size          #       0       ; size used by templates and public Wimp calls\n"
                 "w_s2_opened     #       4       ; private first-open state\n"
                 "w_s2_pair       #       4       ; pending document frame or covering pane\n"
                 "w_s2_document   #       4       ; confirmed two-window document\n"
                 "w_s2_wantx      #       4       ; first requested work-area origin\n"
                 "w_s2_wanty      #       4\n"
                 "s2_frame        *       1\n"
                 "s2_page         *       2\n"
                 "w_s2_size       #       0       ; allocation size")
    windows = wimp / "s" / "Wimp02"
    replace_once(windows, "        MOV     R3,#w_size\n        BL      claimblock\n",
                 "        MOV     R3,#w_s2_size\n        BL      claimblock\n")
    replace_once(windows, "        ; Window is now completely valid\n",
                 "        MOV     R14,#0\n        STR     R14,[handle,#w_s2_opened]\n"
                 "        STR     R14,[handle,#w_s2_pair]\n"
                 "        STR     R14,[handle,#w_s2_document]\n\n"
                 "        ; Window is now completely valid\n")
    replace_once(windows, "        ORR     R14,R14,#ws_open\n        STR     R14,[handle,#w_flags]\n",
                 "        ORR     R14,R14,#ws_open\n        STR     R14,[handle,#w_flags]\n"
                 "        STR     R14,[handle,#w_s2_opened]     ; ws_open makes this word nonzero\n")
    call = "        BL      int_open_window         ; child windows can be opened by a task other than the owner\n"
    replace_once(windows, call, call + "        BLVC    s2_match_page\n")
    replace_once(windows, "s2_menu_bounds_done\n\n        SUB     cx1,cx1,cx0", """s2_menu_bounds_done
        ; Centre new application windows on the primary monitor.
        ; Filer viewers choose their own position, including relative to a parent.
        LDR     R14,s2menu_openblock
        TEQ     userblk,R14
        BEQ     s2_new_window_done
        LDR     R14,newparent
        CMP     R14,#nullptr
        BNE     s2_new_window_done
        LDR     R14,[handle,#w_s2_opened]
        TEQ     R14,#0
        BNE     s2_new_window_done
        LDR     R14,[handle,#w_flags]
        TST     R14,#wf_isapane :OR: wf_backwindow
        BNE     s2_new_window_done
        TST     R14,#wf_icon3
        BEQ     s2_new_window_done
        LDR     R14,primaryviewport
        TEQ     R14,#0
        BEQ     s2_new_window_done
        BL      s2_window_owned_by_filer
        BEQ     s2_new_window_done
        LDR     R14,primaryviewport
        MOV     cx1,R14
        Push    "R0"
        SUB     R0,x1,x0
        SUB     R14,cx1,cx0
        SUBS    R14,R14,R0
        ADDGE   x0,cx0,R14,ASR #1
        MOVLT   x0,cx0
        ; Re-align after halving the spare space. Legacy panes round the
        ; returned origin again when they open against the document frame.
        LDR     R14,dx_1
        BIC     x0,x0,R14
        ADD     x1,x0,R0
        SUB     R0,y1,y0
        SUB     R14,cy1,cy0
        SUBS    R14,R14,R0
        ADDGE   y0,cy0,R14,ASR #1
        LDRGE   R14,dy_1
        BICGE   y0,y0,R14
        ADDGE   y1,y0,R0
        Pull    "R0"
s2_new_window_done

        SUB     cx1,cx1,cx0""")

    replace_once(windows, "        BIC     y0,y0,R14\n;\n; check that size is within the specified min/max window size",
                 "        BIC     y0,y0,R14\n        BL      s2_extend_backdrop\n;\n; check that size is within the specified min/max window size")
    replace_once(windows, "\ndontforceit\n",
                 "\ndontforceit\n        BL      s2_startup_position\n"
                 "        BL      s2_centre_configuration\n        BL      s2_note_pair\n")
    replace_once(windows, "\n        END\n", """
; A splash window may have no title, and browsers can reuse a window
; opened off screen. Catch desktop-centred requests after both bounds
; paths, before the Wimp commits its work area and aligns the children.
s2_startup_position ROUT
        EntryS  "R0,R1,R6-R9"
        LDR     R0,primaryviewport
        CMP     R0,#0
        EXITS   EQ
        LDR     R14,newparent
        CMP     R14,#nullptr
        EXITS   NE
        LDR     R14,s2menu_openblock
        TEQ     userblk,R14
        EXITS   EQ
        LDR     R14,[handle,#w_taskhandle]
        CMP     R14,#0
        EXITS   LE
        LDR     R14,[handle,#w_flags]
        TST     R14,#wf_backwindow
        TSTEQ   R14,#wf_inborder
        EXITS   NE
        LDR     R1,scry0
        CMP     cy1,R1
        EXITS   LE
        LDR     R1,scry1
        CMP     cy0,R1
        EXITS   GE
        ; Only treat a request within 16 OS units of the join as centred.
        ; Test the original rectangle, before clipping or rounding.
        LDR     R6,[userblk,#u_wax0]
        LDR     R7,[userblk,#u_wax1]
        ADD     R6,R6,R7
        LDR     R7,scrx0
        LDR     R8,scrx1
        ADD     R7,R7,R8
        SUBS    R6,R6,R7
        RSBMI   R6,R6,#0
        CMP     R6,#32
        EXITS   HI
        ; Ignore live moves. Permit a layout pass to reissue a centred
        ; open only while the window is still at our initial centre.
        TST     R14,#ws_open
        BEQ     %FT20
        LDR     R6,[handle,#w_wax0]
        LDR     R7,[handle,#w_wax1]
        ADD     R6,R6,R7
        LDR     R7,primaryviewportleft
        ADD     R7,R0,R7,LSL #1
        SUBS    R6,R6,R7
        RSBMI   R6,R6,#0
        CMP     R6,#32
        EXITS   HI
        LDR     R6,[userblk,#u_bhandle]
        CMP     R6,#-1
        EXITS   NE
20
        ; A linked pane follows its owner. A standalone startup panel
        ; can use the pane flag but must be opening at the front.
        TST     R14,#wf_isapane
        LDRNE   R6,[userblk,#u_bhandle]
        CMPNE   R6,#-1
        EXITS   NE
        SUB     R6,cx1,cx0
        SUBS    R7,R0,R6
        EXITS   LT
        BL      s2_window_owned_by_filer
        EXITS   EQ
        LDR     R8,primaryviewportleft
        ADD     cx0,R8,R7,ASR #1
        LDR     R14,dx_1
        BIC     cx0,cx0,R14
        ADD     cx1,cx0,R6
        EXITS

; Impression opens a document frame and a separate borderless page.
; Record only first opens. A move or a reopen cancels a pending match.
s2_note_pair ROUT
        EntryS  "R0,R1"
        MOV     R14,#0
        STR     R14,[handle,#w_s2_pair]
        LDR     R14,primaryviewport
        TEQ     R14,#0
        EXITS   EQ
        LDR     R14,[handle,#w_s2_opened]
        TEQ     R14,#0
        EXITS   NE
        LDR     R14,newparent
        CMP     R14,#nullptr
        EXITS   NE
        LDR     R0,[handle,#w_taskhandle]
        CMP     R0,#0
        EXITS   LE
        LDR     R14,s2menu_openblock
        TEQ     userblk,R14
        EXITS   EQ
        LDR     R0,[handle,#w_flags]
        TST     R0,#wf_backwindow
        TSTEQ   R0,#wf_inborder
        EXITS   NE
        TST     R0,#wf_isapane
        BEQ     %FT10
        TST     R0,#wf_iconbits
        MOVEQ   R14,#s2_page
        STREQ   R14,[handle,#w_s2_pair]
        EXITS
10
        ; Only a redirected title window with both scroll bars qualifies.
        MOV     R1,#wf_icon3 :OR: wf_icon5 :OR: wf_icon7
        AND     R0,R0,R1
        TEQ     R0,R1
        EXITS   NE
        LDR     R14,[userblk,#u_wax0]
        CMP     R14,cx0
        LDREQ   R14,[userblk,#u_way1]
        CMPEQ   R14,cy1
        MOVNE   R14,#s2_frame
        STRNE   R14,[handle,#w_s2_pair]
        BLNE    s2_cascade_document
        EXITS

; Restore the step between consecutive document requests. Use only
; confirmed paired documents from this task as anchors, never dialogs,
; ordinary single-window apps, or documents on the other monitor.
s2_cascade_document ROUT
        EntryS  "R0,R1,R6-R9"
        LDR     R6,[userblk,#u_wax0]
        LDR     R7,[userblk,#u_way1]
        STR     R6,[handle,#w_s2_wantx]
        STR     R7,[handle,#w_s2_wanty]
        LDR     R0,activewinds+lh_forwards
10
        LDR     R14,[R0,#ll_forwards]
        CMP     R14,#nullptr
        EXITS   EQ
        SUB     R1,R0,#w_active_link
        MOV     R0,R14
        LDR     R14,[R1,#w_s2_document]
        CMP     R14,#0
        BEQ     %BT10
        LDR     R8,[R1,#w_taskhandle]
        LDR     R9,[handle,#w_taskhandle]
        CMP     R8,R9
        BNE     %BT10
        LDR     R8,[R1,#w_wax0]
        LDR     R9,[R1,#w_wax1]
        SUB     R9,R9,R8
        SUB     R14,cx1,cx0
        CMP     R9,R14
        BNE     %BT10
        LDR     R9,[R1,#w_way1]
        LDR     R14,[R1,#w_way0]
        SUB     R14,R9,R14
        ADD     R14,R14,cy0
        CMP     R14,cy1
        BNE     %BT10
        LDR     R14,primaryviewportleft
        CMP     R8,R14
        BLT     %BT10
        LDR     R0,primaryviewport
        ADD     R0,R14,R0
        ; If a task repeats its origin, use the observed document step.
        LDR     R14,[R1,#w_s2_wantx]
        SUB     R6,R6,R14
        LDR     R14,[R1,#w_s2_wanty]
        SUB     R7,R14,R7
        ORRS    R14,R6,R7
        MOVEQ   R6,#56
        MOVEQ   R7,#40
        CMP     R6,#128
        CMPLS   R7,#128
        EXITS   HI
        LDR     R14,dx_1
        BIC     R6,R6,R14
        LDR     R14,dy_1
        BIC     R7,R7,R14
        ADD     R8,R8,R6
        SUB     R9,R9,R7
        SUB     R8,R8,cx0
        SUB     R9,R9,cy1
        ; Restart at centre if the next outer frame would overflow.
        LDR     R14,[R1,#w_x1]
        ADD     R14,R14,R6
        CMP     R14,R0
        EXITS   GT
        LDR     R14,[R1,#w_y0]
        SUB     R14,R14,R7
        LDR     R0,scry0
        ADD     R0,R0,#128
        CMP     R14,R0
        EXITS   LT
        ADD     cx0,cx0,R8
        ADD     cx1,cx1,R8
        ADD     cy0,cy0,R9
        ADD     cy1,cy1,R9
        EXITS

; After the public OpenWindow call both siblings are on the active list.
; Check either opening order. Use the Wimp's internal open to preserve
; stacking, scrolling, clipping and invalidation without re-entering here.
s2_match_page ROUT
        EntryS  "R0-R11"
        LDR     R0,[handle,#w_s2_pair]
        CMP     R0,#0
        EXITS   EQ
        LDR     R14,[handle,#w_parent]
        CMP     R14,#nullptr
        EXITS   NE
        CMP     R0,#s2_frame
        BNE     %FT10
        MOV     R8,handle
        LDR     R9,[handle,#w_active_link+ll_backwards]
        LDR     R14,[R9,#ll_backwards]
        CMP     R14,#nullptr
        EXITS   EQ
        SUB     R9,R9,#w_active_link
        B       %FT20
10
        MOV     R9,handle
        LDR     R8,[handle,#w_active_link+ll_forwards]
        LDR     R14,[R8,#ll_forwards]
        CMP     R14,#nullptr
        EXITS   EQ
        SUB     R8,R8,#w_active_link
20
        LDR     R0,[R8,#w_s2_pair]
        CMP     R0,#s2_frame
        LDREQ   R0,[R9,#w_s2_pair]
        CMPEQ   R0,#s2_page
        EXITS   NE
        LDR     R0,[R8,#w_taskhandle]
        LDR     R1,[R9,#w_taskhandle]
        TEQ     R0,R1
        EXITS   NE
        ADD     R14,R8,#w_wax0
        LDMIA   R14,{R1-R4}
        LDR     R0,[R9,#w_wax0]
        LDR     R5,[R9,#w_way0]
        LDR     R6,[R9,#w_wax1]
        LDR     R7,[R9,#w_way1]
        SUB     R6,R6,R0
        SUB     R7,R7,R5
        SUB     R14,R3,R1
        CMP     R6,R14
        SUBEQ   R14,R4,R2
        CMPEQ   R7,R14
        EXITS   NE
        MOV     R14,#0
        STR     R14,[R8,#w_s2_pair]
        STR     R14,[R9,#w_s2_pair]
        MOV     R14,#1
        STR     R14,[R8,#w_s2_document]
        CMP     R0,R1
        CMPEQ   R5,R2
        EXITS   EQ
        Rel     R0,R9
        LDR     R5,[R9,#w_scx]
        LDR     R6,[R9,#w_scy]
        MOV     R7,R0                   ; open behind self to retain stacking
        ; Keep the application's OpenWindow block separate from the
        ; internal one. The pane can be the first or the second call.
        Push    "R8,handle,userblk"
        Push    "R0-R7"
        MOV     userblk,SP
        MOV     R2,#0                   ; standard top-level open
        BL      int_open_window
        Pull    "R0-R7"
        Pull    "R8,handle,userblk"
        EXITS   VS
        CMP     handle,R8
        BEQ     %FT30
        ; Return the actual page bounds to the caller as well. Its
        ; requested position is stale after the internal open.
        ADD     R14,userblk,#u_wax0
        STMIA   R14,{R1-R4}
30
        ; The app may already have cached a page origin before opening
        ; the frame. Use the normal Wimp relayout request once, with
        ; the frame behind itself to retain the current stacking order.
        ; Both pair flags were consumed above, so a reply cannot loop.
        ADD     R14,R8,#w_wax0
        LDMIA   R14,{R1-R6}
        Rel     R0,R8
        MOV     R7,R0
        Push    "R0-R7"
        MOV     R2,R0
        MOV     R1,SP
        MOV     R0,#Open_Window_Request
        BL      int_sendmessage_fromwimp
        ADD     SP,SP,#u_ow1
        EXITS

; Configure uses Toolbox's full-desktop centring, including after a hidden
; first open. Re-centre closed Configure windows when they open on the
; desktop, including when Configure reuses a position from the other layout.
s2_centre_configuration ROUT
        EntryS  "R0,R1,R8"
        LDR     R14,primaryviewport
        TEQ     R14,#0
        EXITS   EQ
        LDR     R14,newparent
        CMP     R14,#nullptr
        EXITS   NE
        LDR     R14,[handle,#w_flags]
        TST     R14,#ws_open
        TSTEQ   R14,#wf_isapane :OR: wf_backwindow
        EXITS   NE
        TST     R14,#wf_icon3
        EXITS   EQ
        LDR     R0,[userblk,#u_wax0]
        LDR     R1,scrx1
        CMP     R0,R1
        EXITS   GE
        LDR     R0,[userblk,#u_wax1]
        LDR     R1,scrx0
        CMP     R0,R1
        EXITS   LE
        LDR     R0,[userblk,#u_way0]
        LDR     R1,scry1
        CMP     R0,R1
        EXITS   GE
        LDR     R0,[userblk,#u_way1]
        LDR     R1,scry0
        CMP     R0,R1
        EXITS   LE
        LDR     R14,[handle,#w_titleflags]
        TST     R14,#if_indirected
        EXITS   EQ
        TST     R14,#if_text
        EXITS   EQ
        LDR     R0,[handle,#w_title]
        LDR     R1,[handle,#w_title+8]
        CMP     R1,#:LEN:"Configuration"+1
        EXITS   LO
        ADD     R1,R0,#:LEN:"Configuration"+1
        SWI     XOS_ValidateAddress
        EXITS   VS
        EXITS   CS
        ADR     R1,s2_configuration_title
        BL      s2_configuration_name_match
        EXITS   NE
        LDR     R0,[handle,#w_taskhandle]
        CMP     R0,#0
        EXITS   LE
        LDR     R1,[wsptr,R0]
        TEQ     R1,#task_unused
        EXITS   EQ
        LDR     R1,[R1,#task_flagword]
        MOV     R1,R1,LSR #flag_versionbit
        ORR     R0,R0,R1,LSL #flag_versionbit
        SWI     XTaskManager_TaskNameFromHandle
        BVS     %FT20
        ADR     R1,s2_configuration_task
        BL      s2_configuration_name_match
        EXITS   NE
        B       %FT30
20
        ; The first visible open can precede Task Manager registration.
        ; In that case, require the Toolbox's centred request as well.
        LDR     R0,[userblk,#u_wax0]
        LDR     R1,[userblk,#u_wax1]
        ADD     R0,R0,R1
        LDR     R1,scrx0
        LDR     R14,scrx1
        ADD     R1,R1,R14
        SUBS    R0,R0,R1
        RSBMI   R0,R0,#0
        LDR     R14,dx_1
        ADD     R14,R14,#1
        CMP     R0,R14,LSL #1
        EXITS   HI
30
        SUB     R0,cx1,cx0
        LDR     R1,primaryviewport
        SUBS    R1,R1,R0
        EXITS   LT
        MOV     R14,#0
        ADD     cx0,R14,R1,ASR #1
        LDR     R14,dx_1
        BIC     cx0,cx0,R14
        ADD     cx1,cx0,R0
        SUB     R0,cy1,cy0
        LDR     R1,scry0
        LDR     R14,scry1
        ADD     R1,R1,R14
        SUB     R1,R1,R0
        MOV     cy0,R1,ASR #1
        LDR     R14,dy_1
        BIC     cy0,cy0,R14
        ADD     cy1,cy0,R0
        EXITS

; R0 and R1 point to text and an expected name. Return EQ on an exact match.
s2_configuration_name_match ROUT
        Entry
10
        LDRB    R14,[R1],#1
        CMP     R14,#0
        BEQ     %FT20
        LDRB    R8,[R0],#1
        TEQ     R8,R14
        EXIT    NE
        B       %BT10
20
        LDRB    R14,[R0]
        CMP     R14,#32
        CMPLT   R14,R14
        EXIT
s2_configuration_title DCB "Configuration",0
s2_configuration_task DCB "Configure",0
        ALIGN

        END
""")
    replace_once(windows, "\nint_open_window\n", """
; Return EQ for a window owned by the desktop Filer task.
s2_window_owned_by_filer ROUT
        Entry   "R0-R2"
        LDR     R0,[handle,#w_taskhandle]
        CMP     R0,#0
        BLE     %FT90
        LDR     R1,[wsptr,R0]
        TEQ     R1,#task_unused
        BEQ     %FT90
        LDR     R1,[R1,#task_flagword]
        MOV     R1,R1,LSR #flag_versionbit
        ORR     R0,R0,R1,LSL #flag_versionbit
        SWI     XTaskManager_TaskNameFromHandle
        BVS     %FT90
        ADR     R1,s2_filer_name
10
        LDRB    R14,[R1],#1
        CMP     R14,#0
        BEQ     %FT20
        LDRB    R2,[R0],#1
        TEQ     R2,R14
        EXIT    NE
        B       %BT10
20
        LDRB    R14,[R0]
        CMP     R14,#32
        CMPLT   R14,R14
        EXIT
90
        MOV     R0,#0
        CMP     R0,#1
        EXIT
s2_filer_name DCB "Filer",0
        ALIGN

; Pinboard reserves an iconbar-height strip across the whole desktop. In
; extended mode give its full-width backdrop the real lower screen edge.
; The iconbar window remains above it on the primary viewport.
s2_extend_backdrop ROUT
        EntryS  "R0,R1,R8"
        LDR     R14,primaryviewport
        TEQ     R14,#0
        EXITS   EQ
        LDR     R14,newparent
        CMP     R14,#nullptr
        EXITS   NE
        LDR     R14,[handle,#w_flags]
        TST     R14,#wf_icon3
        TSTEQ   R14,#wf_isapane
        EXITS   NE
        LDR     R14,scrx0
        TEQ     cx0,R14
        EXITS   NE
        LDR     R14,scrx1
        CMP     cx1,R14
        EXITS   LT
        LDR     R14,scry1
        CMP     cy1,R14
        EXITS   LT
        LDR     R14,scry0
        SUBS    R14,cy0,R14
        EXITS   LE
        CMP     R14,#256
        EXITS   HI
        LDR     R0,[handle,#w_taskhandle]
        CMP     R0,#0
        EXITS   LE
        LDR     R1,[wsptr,R0]
        TEQ     R1,#task_unused
        EXITS   EQ
        LDR     R1,[R1,#task_flagword]
        MOV     R1,R1,LSR #flag_versionbit
        ORR     R0,R0,R1,LSL #flag_versionbit
        SWI     XTaskManager_TaskNameFromHandle
        EXITS   VS
        ADR     R1,s2_pinboard_name
10
        LDRB    R14,[R1],#1
        CMP     R14,#0
        BEQ     %FT20
        LDRB    R8,[R0],#1
        TEQ     R8,R14
        EXITS   NE
        B       %BT10
20
        LDRB    R8,[R0]
        CMP     R8,#32
        EXITS   HI
        LDR     cy0,scry0
        SUB     R0,cy1,cy0
        LDR     R1,[handle,#w_wey1]
        SUB     R0,R1,R0
        LDR     R1,[handle,#w_wey0]
        CMP     R0,R1
        STRLT   R0,[handle,#w_wey0]
        ; Place Pinboard directly above the Wimp's fallback backdrop. The
        ; iconbar may itself be a background window and must stay above it.
        LDR     R0,backwindowhandle
        CMP     R0,#nullptr
        EXITS   EQ
        Abs     R0,R0
        LDR     R14,[R0,#w_flags]
        TST     R14,#ws_open
        EXITS   EQ
        LDR     R1,[R0,#w_active_link+ll_backwards]
        ADD     R8,handle,#w_active_link
        TEQ     R1,R8
        LDREQ   R1,[R1,#ll_backwards]
        ADRL    R8,activewinds+lh_forwards-ll_forwards
        TEQ     R1,R8
        EXITS   EQ
        SUB     R1,R1,#w_active_link
        Rel     R1,R1
        STR     R1,[userblk,#u_bhandle]
        EXITS
s2_pinboard_name DCB "Pinboard",0
        ALIGN

int_open_window
""")


def apply_safe_tiles(wimp):
    options = wimp / "Options" / "s" / "Ursula"
    replace_once(options, "        Option  CanTileManually,        false",
                 "        Option  CanTileManually,        true ")
    tiling = wimp / "s" / "Tiling3D"
    replace_once(tiling, "\t\tmov\tr11,r8\n\n\t\tldr\tr0,=SpriteReason_TileSpriteScaled+512\n",
                 "\t\tmov\tr11,r8\n"
                 "\t\t; A copied seed tile can repeat stray edge pixels in the wide desktop.\n"
                 "\t\t; Reuse the existing individual sprite plots for window backgrounds.\n"
                 "\t\tldr\tr14,primaryviewport\n"
                 "\t\tteq\tr14,#0\n"
                 "\t\tbne\ts2_plot_background_tiles\n"
                 "\t\tldr\tr0,=SpriteReason_TileSpriteScaled+512\n")
    replace_once(tiling, "\t\tbne\t%ft90\n\n\t\tldr\tx0,[handle,#w_wax0]\n",
                 "\t\tbne\t%ft90\n\n"
                 "s2_plot_background_tiles\n"
                 "\t\tldr\tx0,[handle,#w_wax0]\n")

    scrollbars = wimp / "s" / "Wimp10"
    replace_once(scrollbars, 'Tool_SpriteOpTiled\n        Entry   "R0,R1"\n',
                 'Tool_SpriteOpTiled\n        Entry   "R0,R1"\n'
                 '        LDR     R0,primaryviewport\n'
                 '        TEQ     R0,#0\n'
                 '        BEQ     %FT01\n'
                 '        ; Select the existing per-sprite scrollbar fallback.\n'
                 '        SETV\n'
                 '        EXIT\n'
                 '01\n')


def stage(machine, userif, image_size, target, menu_viewports=False, left_layout=False, desktop=False):
    if desktop:
        target += "Ext"
    elif menu_viewports:
        target += "Menus"
    if left_layout:
        if not desktop:
            target += "Left"
    wimp = hostfs / target
    shutil.copytree(source / "Desktop" / "Wimp", wimp, dirs_exist_ok=True)
    headers = wimp / "ExportAsm"
    shutil.copytree(global_headers, headers, dirs_exist_ok=True)
    for folder in sorted(source.rglob("hdr")):
        if folder == global_headers or "OSLib" in folder.parts or not folder.is_dir():
            continue
        for header in folder.iterdir():
            if header.is_file() and not (headers / header.name).exists():
                shutil.copyfile(header, headers / header.name)
    apply_viewport(wimp)
    if menu_viewports or desktop:
        apply_menu_viewports(wimp)
    if desktop:
        apply_desktop_placement(wimp)
        apply_safe_tiles(wimp)
    if left_layout:
        apply_left_layout(wimp, desktop)
        if desktop:
            apply_iconbar_span(wimp)
            apply_impression_alerts(wimp)
    defines = {
        "APCS": "APCS-32", "Machine": machine, "UserIF": userif,
        "ImageSize": image_size, "Locale": "UK", "Options": "Ursula",
    }
    bootstrap = []
    for name, value in defines.items():
        bootstrap.extend((f"        GBLS    {name}", f'{name} SETS "{value}"'))
    bootstrap.extend(("        GET     s.Wimp", "        END"))
    (wimp / "s" / "BuildView").write_text("\n".join(bootstrap) + "\n", encoding="ascii")
    commands = [
        "Set Run$Path HostFS::HostFS.$.DDE.!SetPaths.Lib32.,<Run$Path>",
        f"Dir HostFS::HostFS.$.{target}",
        f"Set Hdr$Path hdr.,HostFS::HostFS.$.{target}.ExportAsm.",
        *(f"Set {name} {value}" for name, value in defines.items()),
        "Set System Ursula",
        "objasm -NoWarn -o o.Wimp s.BuildView",
        "link -rmf -o WimpView o.Wimp",
    ]
    (wimp / "o").mkdir(exist_ok=True)
    (wimp / "BuildWimp,feb").write_text("\n".join(commands) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--machine", default="IOMD")
    parser.add_argument("--userif", default="Iyonix")
    parser.add_argument("--image-size", default="4096K")
    parser.add_argument("--target", choices=("WimpLab", "WimpPi"), default="WimpLab")
    variant = parser.add_mutually_exclusive_group()
    variant.add_argument("--menu-viewports", action="store_true",
                         help="confine native menus to each viewport in a separate Menus target")
    variant.add_argument("--left-layout", action="store_true",
                         help="stage a separate Wimp with ScreenTwo$SecondaryLeft support")
    variant.add_argument("--desktop", action="store_true",
                         help="keep menus on their monitor and centre new desktop windows on the primary")
    args = parser.parse_args()
    stage(args.machine, args.userif, args.image_size, args.target, args.menu_viewports, args.left_layout, args.desktop)
