# Building ScreenExt

Use Python 3.10 or later on the host and a working copy of the 32-bit Acorn/Norcroft DDE in RPCEmu. Install the DDE as `HostFS::HostFS.$.DDE` with its `!SetPaths.Lib32` and `Export.APCS-32.Lib.CLib` trees. The compiler, linker, ObjAsm and CMHG run inside RISC OS. Use a dedicated HostFS directory for the staged build.

From the checkout, pass the host's path to that HostFS directory.

```sh
python tools/build_screenext.py stage /path/to/rpcemu/hostfs
```

Run the generated build script in the RISC OS command line.

```text
*Obey HostFS::HostFS.$.SSExtBuild
```

This builds ScreenExt, SecondScreen and the patched BCMVideo and WindowManager modules. It runs the viewport copy, colour and MDF refresh-rate checks, the BCMVideo mode and pointer policy tests, and the SecondScreen core and firmware mock tests. The test receipts appear in `SSWide`, `BCMExt` and `SSExtOutput` in HostFS.

Package the result on the host.

```sh
python tools/build_screenext.py package /path/to/rpcemu/hostfs build/package
```

The packager checks the build and test receipts, then writes `build/package/!ScreenExt` and `build/package/SHA256SUMS`. It copies the sprite from `riscos/!ScreenExt/!Sprites22,ff9` byte-for-byte. Update that file when editing the artwork.

Create the downloadable ZIP from the checked package.

```sh
python tools/build_screenext.py zip build/package build/ScreenExt-0.5.12.zip --date 2027-01-01
```

The ZIP stores native filenames and Acorn filetype metadata. Its
checksum manifest uses the filenames in the archive.

## Installing the packaged app

Copy the app through RISC OS HostFS so the comma suffixes are translated to RISC OS file types. To copy through a transport that discards file types, assign the types from the suffixes after copying. The file types used here are Obey `&FEB`, Text `&FFF`, BASIC `&FFB`, Absolute `&FF8`, Module `&FFA` and Sprite `&FF9`.

On the Pi, check that the SD card's `config.txt` contains `max_framebuffers=2` and that HDMI1 is connected at startup. Put `!ScreenExt` in the existing `!Boot`'s `Boot.Tasks` directory, run its **Install** file, and restart RISC OS normally. Install copies `!!!ScrnExt` to PreDesk. The loader checks the board revision, ROM module names, versions, byte lengths and both patch files before trying either load. It records the stock module fingerprints for diagnosis only. See the application's `!Help` for controls and log locations.

## Loader checks

### Installing over an existing PreDesk hook

Use a disposable RPCEmu HostFS root with no existing `InstCheck` directory.
Run `python tests/install_check.py stage /path/to/hostfs` on the host,
`*Obey HostFS::HostFS.$.InstCheck.Run` in RISC OS, then
`python tests/install_check.py verify /path/to/hostfs` on the host.
The test redirects the installer's two boot directory variables into
HostFS. It checks a fresh install, replacement of an older hook, an
equal-date reinstall and rollback over a newer hook. It checks the
loader bytes and filetype, the source copy and removal of the legacy
hook. It never runs the loader or changes the active boot sequence.

### Selecting ROM modules

Run `python tests/loader_trial.py /path/to/rpcemu/hostfs` with the local stock module samples named in the script. In an isolated RPCEmu session, run `BASIC -quit HostFS::HostFS.$.TrialCheck`. Check `TrialLog` for 63 passing checks. The harness uses RAM copies of the ROM modules and simulated board replies. It does not install either patch.

## Monitor checks

The native firmware mock tests in `tests/marker_test.c` cover matching identities, distinct serial numbers, invalid EDID data, disconnected outputs and both HDMI enumeration orders. Only the ScreenExt desktop can request a confirmed viewport when both active monitors match. Older clients still receive the usual unavailable result.

## Hardware validation

A Pi 4 user confirmed that the 0.5.12 monitor detection change worked with their two identical monitors before release. That test used the trial build. The release uses the same monitor logic and the same SecondScreen 0.20 module.

The installer shipped in 0.5.11 replaced an existing 0.5.9 PreDesk hook on a physical Pi 4B running 5.31. The test used a 0.5.10 app with the revised Install file. The installed hook matched the app loader byte for byte before and after a normal restart. Both RAM patches loaded, the pointer crossed between displays, HDMI1 readback matched, and stopping restored the 1920 × 1080 desktop.

On a Pi 4B with the 5.31 ROM, the loader used for 0.5.10 identified BCMVideo 0.63 and WindowManager 5.88 after a normal restart. StartupLog confirmed that both replacements loaded. ExtLog recorded a 3840 × 1080 desktop, a matching first frame on HDMI1, successful release and restoration of the 1920 × 1080 desktop. The release loader differs from the tested copy only in its opening comment and log heading.

The earlier Pi 4B test used the stock 5.31 ROM and RAM-loaded modules. At 1440 × 900 with Extend Left, the native test moved a stock Filer window across the displays while HDMI1 held its 1920 × 1080 at 60 Hz signal. The ten-minute soak used three verified DMA buffers in RGB mode and released HDMI1 at the end.

The `!!!ScrnExt` startup passed a normal restart on the spare 5.30 stable card and on the main 5.31 card with the November 2026 stock WindowManager. Both patched modules loaded into RAM. Each card held both outputs at 1920 × 1080 at 60 Hz during the 3840 × 1080 extension. The first complete HDMI1 frame matched firmware readback, and Wimp Quit released HDMI1 and restored the original desktop.

The BASIC diagnostics in `tests` are templates for a disposable test directory. Substitute the native directory path and geometry before running them. `ScreenExtCheck` records icon placement, HDMI timing and claim release. `ScreenExtPlace` exercises native window placement and title-bar dragging.

`IconbarCheck` exercises the native RISC OS iconbar geometry in RPCEmu with the ScreenExt Iyonix test WindowManager loaded. Set `@REPORT@` to a writable native path. The test covers both extension directions, switching back to the primary-only bar and returning to a single desktop.

`FilerPlacement` checks the native Filer's requested window coordinates in the
RPCEmu viewport build. For its 1920 × 1080 test, set `@PRIMARY@` to `1920` OS
units, set `@SECONDARYLEFT@` to `0` or `1`, and substitute a writable
`@ROOT@` with `Left` and `Right` subdirectories. Run it as a Wimp task. Move
the emulator pointer to the pixel coordinates in `AtLeft` and then
`AtRight` as the files appear. Read the result in `FilerLog`. Remove
the marker files before a repeat run.

Run `DocPlace` and `DocDraw` as separate Wimp tasks in a disposable
RPCEmu desktop with the staged IOMD WimpView loaded. They switch desktop
modes and change the ScreenTwo viewport variables. Both use a 1920 × 1080
emulated screen with a 1920 OS unit primary viewport. Read the fresh
HostFS root files `DocLayout` and `DocRedraw`. Expect 23 placement passes
and two first-layout passes, each log ending with DONE and no failures.
These cover the two frame and page opening orders, successive offsets,
unrelated windows, both desktop directions and single-screen behaviour.
Check Impression's own warning separately on the physical monitors.

Run `AlertCheck` and `AlertPaint` in the same disposable desktop without
the separate ExtAlert diagnostic loaded. These BASIC tests register as
Impression Style and simulate the ABI alert notifications and geometry
queries. They do not need a copy of Impression. `FirstAuto` should contain
22 passes, including a first alert before the initial poll, a second alert,
a task with a similar name, both directions, cancellation and single-screen
use. `DirtyTest` should contain six passes including a redraw over the
dismissed box in each direction. Both logs should finish with DONE.

On a Pi, check that the first missing-font alert appears on HDMI0 after a
restart. Check that OK works, the background repaints and the pointer
can still move onto HDMI1. Leave the standalone ExtAlert diagnostic
unloaded during this check.

## Licence files

The package step copies LICENSE and NOTICES.md into !ScreenExt as the
RISC OS text files Licence and Notices. A ZIP build rejects missing or
outdated copies. The upstream sources stay intact. The staging scripts
mark modified assembly files before they are assembled.
