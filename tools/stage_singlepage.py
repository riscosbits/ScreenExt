"""Stage an isolated BCMVideo build and an executable test of its ARM routine."""

import shutil

from stage_wimp import global_headers, hostfs, lab, replace_once, source

target = hostfs / "BCMPage"
native = "HostFS::HostFS.$.BCMPage"
upstream = source / "Video" / "HWSupport" / "BCMVideo"


def stage(snapshot=False):
    target = hostfs / ("BCMExt" if snapshot else "BCMPage")
    native = f"HostFS::HostFS.$.{target.name}"
    shutil.copytree(upstream, target, dirs_exist_ok=True)
    exports = target / "ExportAsm"
    shutil.copytree(global_headers, exports, dirs_exist_ok=True)
    for folder in sorted(source.rglob("hdr")):
        if folder == global_headers or "OSLib" in folder.parts or not folder.is_dir():
            continue
        for header in folder.iterdir():
            if header.is_file() and not (exports / header.name).exists():
                shutil.copyfile(header, exports / header.name)

    driver = target / "s" / "BCMVideo"
    for header in ("ListOpts", "Macros", "System", "ModHand", "Services", "BCM2835Reg",
                   "ResourceFS", "PCI", "Proc", "FSNumbers", "NewErrors", "DMA", "VideoDevice",
                   "HALEntries", "VduExt", "VIDCList", "BCMSupport", "VCHIQ", "RTSupport",
                   "Portable", "OSMem"):
        replace_once(driver, f"        GET     {header}\n", f"        GET     Hdr:{header}\n")
    replace_once(driver, "        BL      CalcScreenSize\n",
                 "        BL      CalcScreenSize\n"
                 "        BL      ScreenTwoCapVirtualHeight\n")
    replace_once(driver, "        GET     GraphicsV.s\n",
                 "        GET     s.SinglePage\n        GET     s.NativePointer\n        GET     s.GraphicsV\n")
    for name in ("GVOverlay", "Debug", "Dispmanx", "HWPointer", "GenCmd", "TVService", "GPUMode"):
        replace_once(driver, f"        GET     {name}.s\n", f"        GET     s.{name}\n")
    graphics = target / "s" / "GraphicsV"
    replace_once(graphics, "        GET     GraphicsV\n", "        GET     Hdr:GraphicsV\n")
    replace_once(graphics, "        BICGT   r0, r0, #GVDisplayFeature_HardwarePointer\n",
                 "        BICGT   r0, r0, #GVDisplayFeature_HardwarePointer\n"
                 "        BL      ScreenTwoUseSoftwarePointer\n"
                 "        BICEQ   r0, r0, #GVDisplayFeature_HardwarePointer\n")
    pointer = target / "s" / "HWPointer"
    replace_once(pointer, "        BNE     %FT50\n        EXIT\n05\n",
                 "        BNE     %FT50\n"
                 "        BL      ScreenTwoUseSoftwarePointer\n"
                 "        BNE     %FT04\n"
                 "        LDR     r2,HWPXCoord\n"
                 "        BL      ScreenTwoPrimaryPointerX\n"
                 "        BVS     %FT50\n"
                 "        ; Claim the call when the primary hardware cursor already exists.\n"
                 "        MOV     r0,#0\n"
                 "        STR     r0,[sp,#4*4]\n"
                 "04\n"
                 "        EXIT\n05\n")
    replace_once(pointer, "50\n        ; The pointer will fail",
                 "50\n"
                 "        ; Leave the vector unclaimed when the pointer is on HDMI1\n"
                 "        ; or its image could straddle the desktop split.\n"
                 "        LDR     r2,HWPXCoord\n"
                 "        BL      ScreenTwoPrimaryPointerX\n"
                 "        MOVVS   r0,#0\n"
                 "        BVS     %FT70\n"
                 "        ; The pointer will fail")
    replace_once(pointer, "        LDR     r2, HWPXCoord\n        LDR     r3, XScale\n",
                 "        LDR     r2, HWPXCoord\n"
                 "        Push    \"lr\"\n"
                 "        BL      ScreenTwoPrimaryPointerX\n"
                 "        Pull    \"lr\"\n"
                 "        BVS     %FT90\n"
                 "        LDR     r3, XScale\n")
    replace_once(target / "VersionASM", 'Module_HelpVersion      SETS    "0.63 (05 Jun 2024)"',
                 'Module_HelpVersion      SETS    "0.63 (05 Jun 2024) ScreenTwo native pointer lab PSR fix"')
    if snapshot:
        replace_once(target / "VersionASM", 'PSR fix"', 'PSR fix ScreenExt snapshot direct choices sized larger viewports"')
        replace_once(driver, "        STR     r0, mbyoff\n\n        mov     r0, sp\n",
                     "        STR     r0, mbyoff\n        BL      ScreenExtModeOffset\n\n        mov     r0, sp\n")
        replace_once(driver, "        MOV     r4, #0 ; X offset\n", "        LDR     r4, mbxoff ; X offset\n")
        replace_once(driver, "DMA_Chan         #       4 ; DMA channel registers\n",
                     "DMA_Chan         #       4 ; DMA channel registers\n"
                     "ScreenExtBuffer  #       4 ; logical snapshot buffer\n"
                     "ScreenExtBufferPhys #    4 ; physical snapshot buffer\n"
                     "ScreenExtGPUStart #      4 ; GPU RAM physical base\n"
                     "ScreenExtGPUEnd   #      4 ; GPU RAM physical end\n")
        replace_once(driver, "        STR     r2, tagbuffer_busy\n",
                     "        STR     r2, tagbuffer_busy\n        STR     r2,ScreenExtBuffer\n")
        replace_once(driver, "        ; With 32MB GPU memory, 1920x1200x32bpp * 2 (= ~17.5MB) is too much\n",
                     "        STR     r1,ScreenExtGPUStart\n"
                     "        ADD     r0,r1,r2\n"
                     "        STR     r0,ScreenExtGPUEnd\n"
                     "        ; With 32MB GPU memory, 1920x1200x32bpp * 2 (= ~17.5MB) is too much\n")
        replace_once(driver, "        LDR     r0, tagbuffer\n        SWI     XPCI_RAMFree\n",
                     "        LDR     r0,ScreenExtBuffer\n        CMP     r0,#0\n        SWINE   XPCI_RAMFree\n"
                     "        LDR     r0, tagbuffer\n        SWI     XPCI_RAMFree\n")
        replace_once(graphics, 'GV_Render\n        Push    "r0-r3"\n',
                     'GV_Render\n        Push    "r0-r3"\n'
                     '        LDR     r0,=ScreenExtRenderCode\n        CMP     r1,r0\n'
                     '        BEQ     ScreenExtCapture\n')
        replace_once(driver, "        GET     s.GraphicsV\n",
                     "        GET     s.GraphicsV\n        GET     s.ExtSnap\n")
        shutil.copyfile(lab / "ScreenExtSnapshot.asm", target / "s" / "ExtSnap")
    for name in ("SinglePage", "NativePointer"):
        shutil.copyfile(lab / f"{name}.asm", target / "s" / name)
    (target / "c").mkdir(exist_ok=True)
    (target / "o").mkdir(exist_ok=True)
    shutil.copyfile(lab / "singlepage_test.c", target / "c" / "PageTest")
    (target / "s" / "PageAbi").write_text('''        AREA |C$$code|, CODE, READONLY
        EXPORT test_virtual_height
        EXPORT test_software_pointer
        EXPORT test_primary_pointer_x
        ^       0,r12
mbxvres #       4
mbxres  #       4
mbyres  #       4
mbpitch #       4
mbxoff  #       4
test_virtual_height
        STMFD   sp!, {r4,r9,lr}
        LDR     r4, [sp,#12]
        MOV     r9, r3
        BL      ScreenTwoCapVirtualHeight
        MOV     r0, r4
        LDMFD   sp!, {r4,r9,pc}
test_software_pointer
        STMFD   sp!, {r0-r3,lr}
        MOV     r12, sp
        BL      ScreenTwoUseSoftwarePointer
        MOVEQ   r0, #1
        MOVNE   r0, #0
        ADD     sp, sp, #16
        LDMFD   sp!, {pc}
test_primary_pointer_x
        STMFD   sp!, {r4,r5,lr}
        LDR     r4,[sp,#12]
        LDR     r5,[sp,#16]
        STMFD   sp!, {r0-r4}
        MOV     r12,sp
        MOV     r2,r5
        BL      ScreenTwoPrimaryPointerX
        MOVVC   r0,r2
        MVNVS   r0,#0
        ADD     sp,sp,#20
        LDMFD   sp!, {r4,r5,pc}
        GET     s.SinglePage
        GET     s.NativePointer
        END
''', encoding="ascii")
    (target / "Build,feb").write_text(f'''Set Compiler$Dir HostFS::HostFS.$.DDE
Set Run$Path <Compiler$Dir>.!SetPaths.Lib32.,<Run$Path>
Set C$Path <Compiler$Dir>.Export.APCS-32.Lib.CLib.
Set C$LibRoot C:
Dir {native}
Set Hdr$Path hdr.,{native}.ExportAsm.
Set APCS APCS-32
Set System Ursula
Set Machine RPi
Set Locale UK
Set Options Ursula
objasm -NoWarn -o o.PageAbi s.PageAbi {{ > {native}.PolicyAsm }}
cc -IC: -c99 -strict -Otime -o PageTest c.PageTest o.PageAbi {{ > {native}.PolicyBuild }}
PageTest {{ > {native}.PolicyTest }}
objasm -NoWarn -o o.BCMVideo s.BCMVideo {{ > {native}.DriverAsm }}
link -rmf -o BCMVideo o.BCMVideo {{ > {native}.DriverLink }}
''', encoding="ascii")
    (target / "Boot,feb").write_text(f'''WimpSlot -min 4096K
WimpTask Obey {native}.Build
''', encoding="ascii")


if __name__ == "__main__":
    stage()
