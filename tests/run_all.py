"""Builds the firmware and runs all tests in parallel; they need no hardware.

usage: run_all.py AVR_GCC_BIN_DIR [--node NODE] [--avr8js DIR] [--jobs N] [--dump FILE]

First: npm install (the AVR emulator avr8js).
--dump: a copy of a device made with tools/read_device.py --flash 0 0x1ef00 FILE; only then the boot loader can be
tested, as its code is in no firmware package.
"""
import argparse
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build import NAME, VERSION, build  # noqa: E402
MODULES = ["controller_pipeline", "controller_io", "console_device", "usb_host", "bluetooth_c", "system", "gpc_vm_c"]
SCENES = ["hub dualsense", "hub bt dualsense", "hub edge", "hub late", "hub only ds4", "hub only dualsense"] + [
    f"real hub {way}{order} {slow}" for way in ("cable", "bt") for order in ("", " swapped") for slow in (-1, 0, 3)]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("gcc")
    p.add_argument("--node", default=shutil.which("node"))
    p.add_argument("--avr8js", default=str(ROOT / "node_modules/avr8js"))
    p.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    p.add_argument("--dump")
    a = p.parse_args()
    if not a.node:
        p.error("node was not found")
    gcc, js = str(Path(a.gcc).resolve()), str(Path(a.avr8js).resolve())
    build(gcc)                                            # never test an old image
    firmware = lambda seed, version, *scene: ["verify_firmware", js, gcc, "12000", str(seed), str(version), *scene]
    jobs = [firmware(s, VERSION) for s in range(1, 9)] + [firmware(s, 124) for s in range(1, 4)] + [firmware(1, VERSION, s) for s in SCENES]
    jobs += [[f"verify_{m}", js, gcc] for m in MODULES] + [[f"verify_{m}", js] for m in ("gpc_vm", "bluetooth", "crc")]
    jobs += [["verify_dualsense", js, str(VERSION)], ["verify_updater"]]
    if a.dump:
        jobs.append(["verify_bootloader", js, gcc, a.dump, str(ROOT / "build" / NAME), str(ROOT / f"build/v{VERSION}.bin")])
    env = os.environ | {"ELECTRON_RUN_AS_NODE": "1"}      # so that --node can also be an Electron program

    def run(job):
        program = [sys.executable, "-B", str(ROOT / "tests/verify_updater.py")] if job[0] == "verify_updater" else [a.node, str(ROOT / f"tests/{job[0]}.mjs")]
        r = subprocess.run([*program, *job[1:]], capture_output=True, text=True, encoding="utf-8", errors="replace", env=env)
        return job, r.returncode, r.stdout + r.stderr

    failed = 0
    with ThreadPoolExecutor(a.jobs) as pool:
        for job, code, text in pool.map(run, jobs):
            failed += code != 0
            print("ok    " if code == 0 else "FAILED", job[0], *job[4:] if job[0] == "verify_firmware" else "", flush=True)
            if code:
                print(text[-3000:])
    print(f"{len(jobs) - failed} of {len(jobs)} passed" + ("" if a.dump else "; boot loader not tested (--dump)"))
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
