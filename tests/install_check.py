"""Stage or verify the ScreenExt Install test in an isolated RPCEmu HostFS."""

import argparse
import os
from pathlib import Path


APP = Path(__file__).resolve().parents[1] / "riscos" / "!ScreenExt"
HOOK = "!!!ScrnExt,ffb"
ROOT = "HostFS::HostFS.$.InstCheck"
CASES = {"Fresh": None, "Upgrade": -86400, "SameDate": 0, "Rollback": 86400}


def stage(folder):
    # Only redirect the two boot directory variables. Never point the test
    # installer at the guest's own PreDesk, even on a failed test run.
    script = (APP / "Install,feb").read_bytes()
    script = script.replace(b"<Boot$ToBeTasks>", b"<ICheck$Tasks>")
    script = script.replace(b"<Boot$ToBeLoaded>", b"<ICheck$PreDesk>")
    if b"boot$" in script.lower():
        raise ValueError("Unredirected Boot reference")
    folder.mkdir()
    (folder / "Install,feb").write_bytes(script)
    commands = []
    for name, delta in CASES.items():
        app = folder / name / "Tasks/!ScreenExt"
        dest = folder / name / "PreDesk"
        app.mkdir(parents=True)
        dest.mkdir()
        source = app / HOOK
        source.write_bytes((APP / HOOK).read_bytes())
        stamp = 1700000000
        os.utime(source, (stamp, stamp))
        if delta is not None:
            (dest / HOOK).write_bytes(b"10 REM previous loader\n")
            os.utime(dest / HOOK, (stamp + delta, stamp + delta))
            (dest / "ScreenExt,feb").write_bytes(b"| Legacy hook\n")
        commands.extend([
            f"Set ICheck$Tasks {ROOT}.{name}.Tasks",
            f"Set ICheck$PreDesk {ROOT}.{name}.PreDesk",
            f"Obey {ROOT}.Install",
        ])
    commands.extend(["Unset ICheck$Tasks", "Unset ICheck$PreDesk",
                     "Echo Done { > " + ROOT + ".Done }"])
    (folder / "Run,feb").write_bytes(("\n".join(commands) + "\n").encode("ascii"))
    print(f"Run *Obey {ROOT}.Run in RPCEmu, then verify on the host.")


def verify(folder):
    if not (folder / "Done,ffd").is_file():
        raise SystemExit("The guest test did not finish")
    expected = (APP / HOOK).read_bytes()
    failed = []
    for name in CASES:
        source = folder / name / "Tasks/!ScreenExt" / HOOK
        dest = folder / name / "PreDesk"
        if (not source.is_file() or source.read_bytes() != expected or
                set(dest.iterdir()) != {dest / HOOK} or
                (dest / HOOK).read_bytes() != expected):
            failed.append(name)
    if failed:
        raise SystemExit("Installer mismatch in " + ", ".join(failed))
    print("PASS: fresh install, upgrade, identical date and rollback")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["stage", "verify"])
    parser.add_argument("hostfs", type=Path)
    args = parser.parse_args()
    (stage if args.action == "stage" else verify)(args.hostfs / "InstCheck")
