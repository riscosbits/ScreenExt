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
    path.write_bytes(data.replace(before, after, 1))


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
                 'ScreenTwo lab desktop backdrop left layout iconbar span Filer placement RB-000005 safe tiles"')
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


def apply_desktop_placement(wimp):
    replace_once(wimp / "VersionASM",
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo lab menus"',
                 'Module_HelpVersion      SETS    "5.88 (21 Nov 2026) ScreenTwo lab desktop backdrop"')
    replace_once(wimp / "s" / "Wimp01", "w_size          #       0       ; end of window data",
                 "w_size          #       0       ; size used by templates and public Wimp calls\n"
                 "w_s2_opened     #       4       ; private first-open state\n"
                 "w_s2_size       #       0       ; allocation size")
    windows = wimp / "s" / "Wimp02"
    replace_once(windows, "        MOV     R3,#w_size\n        BL      claimblock\n",
                 "        MOV     R3,#w_s2_size\n        BL      claimblock\n")
    replace_once(windows, "        ; Window is now completely valid\n",
                 "        MOV     R14,#0\n        STR     R14,[handle,#w_s2_opened]\n\n"
                 "        ; Window is now completely valid\n")
    replace_once(windows, "        ORR     R14,R14,#ws_open\n        STR     R14,[handle,#w_flags]\n",
                 "        ORR     R14,R14,#ws_open\n        STR     R14,[handle,#w_flags]\n"
                 "        STR     R14,[handle,#w_s2_opened]     ; ws_open makes this word nonzero\n")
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
        ADD     x1,x0,R0
        SUB     R0,y1,y0
        SUB     R14,cy1,cy0
        SUBS    R14,R14,R0
        ADDGE   y0,cy0,R14,ASR #1
        ADDGE   y1,y0,R0
        Pull    "R0"
s2_new_window_done

        SUB     cx1,cx1,cx0""")

    replace_once(windows, "        BIC     y0,y0,R14\n;\n; check that size is within the specified min/max window size",
                 "        BIC     y0,y0,R14\n        BL      s2_extend_backdrop\n;\n; check that size is within the specified min/max window size")
    replace_once(windows, "\ndontforceit\n", "\ndontforceit\n        BL      s2_centre_configuration\n")
    replace_once(windows, "\n        END\n", """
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
