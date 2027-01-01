"""Stage a native RISC OS build and package its verified outputs."""

import argparse
from datetime import date, datetime, time, timezone
from hashlib import sha256
from pathlib import Path
from struct import pack, pack_into, unpack_from
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

import stage_singlepage
import stage_wimp


root = Path(__file__).resolve().parents[1]
src = root / "src"
tests = root / "tests"
resources = root / "riscos" / "!ScreenExt"
native = "HostFS::HostFS.$."
compiler = """Set Compiler$Dir HostFS::HostFS.$.DDE
Set Run$Path <Compiler$Dir>.!SetPaths.Lib32.,<Run$Path>
Set C$Path <Compiler$Dir>.Export.APCS-32.Lib.CLib.
Set C$LibRoot C:
"""
build_outputs = (
    "SSWide/BuildDone,ffd", "SSWide/ScreenExt,ff8", "SSWide/CropResult,ffd", "SSWide/ModeResult,ffd",
    "WimpPiExt/WimpView,ffa", "WimpLabExt/WimpView,ffa",
    "WimpPiExt/o/Wimp", "WimpLabExt/o/Wimp",
    "BCMExt/BCMVideo,ffa", "BCMExt/o/BCMVideo", "BCMExt/PolicyTest,ffd",
    "SSExtOutput/SecondScreen,ffa", "SSExtOutput/CoreResult,ffd", "SSExtOutput/MarkResult,ffd",
)


def put(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def stage(hostfs):
    for name in build_outputs:
        (hostfs / name).unlink(missing_ok=True)
    stage_wimp.hostfs = hostfs
    stage_singlepage.hostfs = hostfs
    stage_wimp.stage("RPi", "Raspberry", "5120K", "WimpPi", desktop=True, left_layout=True)
    stage_wimp.stage("IOMD", "Iyonix", "4096K", "WimpLab", desktop=True, left_layout=True)
    stage_singlepage.stage(snapshot=True)

    wide = hostfs / "SSWide"
    output = hostfs / "SSExtOutput"
    for target in (wide, output):
        (target / "o").mkdir(parents=True, exist_ok=True)
        for header in src.glob("*.h"):
            put(target / "h" / header.stem, header.read_bytes())
    for name in ("screenext", "client", "loader", "probe", "surface"):
        put(wide / "c" / name, (src / f"{name}.c").read_bytes())
    crop_test = (b"#define main wideview_main\n" + (src / "screenext.c").read_bytes() +
                 b"\n#undef main\n" + (tests / "viewport_copy_test.c").read_bytes())
    put(wide / "c" / "CropCheck", crop_test)
    mode_test = (b"#define main wideview_main\n#define _kernel_swi_c mode_test_swi_c\n" +
                 (src / "screenext.c").read_bytes() + b"\n#undef main\n#undef _kernel_swi_c\n" +
                 (tests / "mode_choice_test.c").read_bytes())
    put(wide / "c" / "ModeCheck", mode_test)
    for name in ("module", "platform", "probe", "surface"):
        put(output / "c" / name, (src / f"{name}.c").read_bytes())
    put(output / "s" / "dmacopy", (src / "dmacopy.s").read_bytes())
    module_header = (src / "modhead.cmhg").read_text(encoding="ascii").encode("ascii")
    standard, swis = module_header.split(b"#ifdef SS_SWI_CHUNK\n", 1)
    put(output / "cmhg" / "modhead", standard + swis.replace(b"SS_SWI_CHUNK", b"0x5FF80").replace(b"#endif\n", b""))
    put(output / "c" / "CoreTest", (tests / "core_test.c").read_bytes())
    put(output / "c" / "MarkTest", (tests / "marker_test.c").read_bytes())

    recipe = compiler + f"""Dir {native}SSWide
cc -IC: -c99 -strict -Otime -o ScreenExt c.screenext c.client c.surface c.loader c.probe
cc -IC: -c99 -strict -Otime -o CropCheck c.CropCheck c.client c.surface c.loader c.probe
Run CropCheck {{ > {native}SSWide.CropResult }}
cc -IC: -c99 -strict -Otime -o ModeCheck c.ModeCheck c.client c.surface c.loader c.probe
Run ModeCheck {{ > {native}SSWide.ModeResult }}
Obey {native}WimpPiExt.BuildWimp
Obey {native}WimpLabExt.BuildWimp
Obey {native}BCMExt.Build
Dir {native}SSExtOutput
objasm -o o.dmacopy s.dmacopy
cmhg -o o.modhead -d h.modhead cmhg.modhead
cc -IC: -c99 -Otime -zM -c -DSS_SWI_CHUNK=0x5FF80 c.module c.platform c.probe c.surface
link -rmf -o SecondScreen o.modhead o.module o.platform o.probe o.surface o.dmacopy C:o.stubs
cc -IC: -c99 -Otime -o SSCoreTest c.CoreTest c.probe c.surface
cc -IC: -c99 -Otime -c -o o.markplat -D_kernel_swi=ss_test_swi c.platform
cc -IC: -c99 -Otime -o SSMarkTest c.MarkTest o.markplat c.probe c.surface o.dmacopy
Run SSCoreTest {{ > {native}SSExtOutput.CoreResult }}
Run SSMarkTest {{ > {native}SSExtOutput.MarkResult }}
Echo ScreenExt build complete {{ > {native}SSWide.BuildDone }}
"""
    put(hostfs / "SSExtBuild,feb", recipe.encode("ascii"))
    print(f"Staged {hostfs / 'SSExtBuild,feb'}")


def licence_files():
    return {"Licence,fff": (root / "LICENSE").read_bytes(),
            "Notices,fff": (root / "NOTICES.md").read_bytes()}


def package(hostfs, destination):
    if b"ScreenExt build complete" not in (hostfs / "SSWide/BuildDone,ffd").read_bytes():
        raise ValueError("The native build did not complete")
    checks = (
        ("SSWide/CropResult,ffd", b"PASS: native red, green and blue"),
        ("SSWide/ModeResult,ffd", b"PASS: MDF rate fallback"),
        ("BCMExt/PolicyTest,ffd", b"PASS"),
        ("SSExtOutput/CoreResult,ffd", b"SecondScreen core tests passed"),
        ("SSExtOutput/MarkResult,ffd", b"Identical display detection, distinct serials, active HDMI0 and invalid EDID guards passed"),
        ("SSExtOutput/MarkResult,ffd", b"HDMI1 guard, DMA buffers, pixel readback, full-screen updates and cleanup passed"),
    )
    for path, expected in checks:
        if expected not in (hostfs / path).read_bytes():
            raise ValueError(f"Native test failed: {path}")
    driver = bytearray((hostfs / "BCMExt/BCMVideo,ffa").read_bytes())
    wimp = (hostfs / "WimpPiExt/WimpView,ffa").read_bytes()
    module = (hostfs / "SSExtOutput/SecondScreen,ffa").read_bytes()
    if b"snapshot direct choices sized" not in driver or b"left layout iconbar span" not in wimp or b"SnapshotStep" not in module:
        raise ValueError("The native modules did not match the ScreenExt build")
    if unpack_from("<I", module, 28)[0] != 0x5FF80:
        raise ValueError("SecondScreen was built with an incorrect SWI base")
    pack_into("<I", driver, 8, unpack_from("<I", driver, 8)[0] & ~(1 << 31))
    files = {path.name: path.read_bytes() for path in resources.iterdir() if path.is_file()}
    files.update(licence_files())
    if "!Sprites22,ff9" not in files:
        raise ValueError("The ScreenExt sprite source is missing")
    files.update({"BCMSoft,ffa": driver, "WimpView,ffa": wimp, "SecondScreen,ffa": module,
                  "ScreenExt,ff8": (hostfs / "SSWide/ScreenExt,ff8").read_bytes()})
    for name, content in files.items():
        put(destination / "!ScreenExt" / name, content)
    manifest = "".join(f"{sha256(data).hexdigest()}  !ScreenExt/{name}\n" for name, data in sorted(files.items()))
    put(destination / "SHA256SUMS", manifest.encode("ascii"))
    put(destination / "InstallationGuide.txt", (root / "InstallationGuide.txt").read_bytes())
    print(f"Packaged and checked {destination / '!ScreenExt'}")


def release_zip(package_dir, destination, release_date):
    moment = datetime.combine(release_date, time(), timezone.utc)
    epoch = datetime(1900, 1, 1, tzinfo=timezone.utc)
    stamp = int((moment - epoch).total_seconds()) * 100
    files = []
    names = set()
    for name, expected in licence_files().items():
        path = package_dir / "!ScreenExt" / name
        if not expected.strip() or not path.is_file() or path.read_bytes() != expected:
            raise ValueError(f"Missing or stale {name}. Run the package step again.")
    for path in sorted((package_dir / "!ScreenExt").iterdir()):
        name, separator, suffix = path.name.rpartition(",")
        if (not path.is_file() or not separator or not name or len(suffix) != 3 or
                any(c not in "0123456789abcdefABCDEF" for c in suffix) or name in names):
            raise ValueError(f"Expected a HostFS-typed application file: {path}")
        names.add(name)
        files.append((f"!ScreenExt/{name}", path.read_bytes(), int(suffix, 16)))
    if not files:
        raise ValueError("The packaged application is empty")
    files.append(("InstallationGuide.txt", (package_dir / "InstallationGuide.txt").read_bytes(), 0xfff))
    manifest = "".join(f"{sha256(data).hexdigest()}  {name}\n" for name, data, _ in files)
    files.append(("SHA256SUMS", manifest.encode("ascii"), 0xfff))

    destination.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(destination, "w") as output:
        directory = ZipInfo("!ScreenExt/", moment.timetuple()[:6])
        directory.create_system = 13  # Acorn RISC OS.
        directory.external_attr = 0x10
        output.writestr(directory, b"")
        for name, data, filetype in files:
            item = ZipInfo(name, moment.timetuple()[:6])
            item.create_system = 13
            item.external_attr = 0x01800000
            load = 0xfff00000 | (filetype << 8) | (stamp >> 32)
            item.extra = pack("<HH4sIIII", 0x4341, 20, b"ARC0", load, stamp & 0xffffffff, 0x23, 0)
            output.writestr(item, data, ZIP_DEFLATED)

    with ZipFile(destination) as check:
        bad_file = check.testzip()
        if bad_file is not None:
            raise ValueError(f"ZIP member failed its CRC check: {bad_file}")
    print(f"Packaged RISC OS ZIP {destination}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    for name in ("stage", "package"):
        subparser = commands.add_parser(name)
        subparser.add_argument("hostfs", type=Path)
        if name == "package":
            subparser.add_argument("destination", type=Path)
    archive_parser = commands.add_parser("zip")
    archive_parser.add_argument("package", type=Path)
    archive_parser.add_argument("destination", type=Path)
    archive_parser.add_argument("--date", required=True, type=date.fromisoformat)
    options = parser.parse_args()
    if options.action == "stage":
        stage(options.hostfs.resolve())
    elif options.action == "package":
        package(options.hostfs.resolve(), options.destination.resolve())
    else:
        release_zip(options.package.resolve(), options.destination.resolve(), options.date)
