"""Builds VEXX from the player's own disc image.

  python tools/setup.py install GAME.ISO   unpack, translate, compile
  python tools/setup.py update             translate and compile with the files already unpacked
  python tools/setup.py regen | build      one half of it (development)

Runs with the Python of toolchain/llvm-mingw; capstone, cmake and ninja are in toolchain/py.
The launcher reads lines starting with "@@": "@@ PERCENT STEP" and "@@ error CODE".
"""
import ctypes
import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import xiso

ROOT = Path(__file__).resolve().parent.parent
GAME = ROOT / "game"
XBE = GAME / "default.xbe"
DONE = GAME / ".complete"
STAMP = ROOT / "build/installed.txt"
GEN = ROOT / "src/recomp/gen"
BIN = ROOT / "toolchain/llvm-mingw/bin"
PY = ROOT / "toolchain/py"
LOGS = ROOT / "logs"
# src/vexx_hooks.c and config/seeds.json hold addresses of exactly this executable.
XBE_SHA256 = "7d321c2d7248f23c552d056c49a41a3665f51d415c25ca853c05358df0272da1"


class SetupError(Exception):
    """args[0] is a code the launcher translates."""


def progress(percent, step):
    print(f"@@ {percent:.0f} {step}", flush=True)


def extract(iso):
    progress(0, "extract")
    try:
        with open(iso, "rb") as f:
            entries = sorted(xiso.files(f))
            xbe = next((e for e in entries if e[0].lower() == "default.xbe"), None)
            if not xbe:
                raise SetupError("not-vexx")
            f.seek(xbe[1])
            if hashlib.sha256(f.read(xbe[2])).hexdigest() != XBE_SHA256:
                raise SetupError("not-vexx")
            total, done = sum(e[2] for e in entries), 0
            if not DONE.exists() and shutil.disk_usage(ROOT).free < total + 500_000_000:
                raise SetupError("disk-full")
            # Nothing is touched before the image has proved to be the right one.
            STAMP.unlink(missing_ok=True)
            DONE.unlink(missing_ok=True)
            for path, offset, size in entries:
                progress(20 * done / total, "extract")
                xiso.extract(f, GAME / path, offset, size)
                done += size
    except ValueError as e:         # no game partition, unsafe name, truncated
        print(e)
        raise SetupError("bad-iso")
    DONE.touch()


def run(name, args, cwd, on_line=None):
    env = dict(os.environ, PYTHONUTF8="1", PYTHONPATH=str(PY), PATH=f"{BIN};{os.environ['PATH']}")
    with open(LOGS / f"{name}.log", "w", encoding="utf-8") as log:
        p = subprocess.Popen([str(a) for a in args], cwd=cwd, env=env, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
        for line in p.stdout:
            log.write(line)
            if on_line:
                on_line(line)
    if p.wait():
        print((LOGS / f"{name}.log").read_text(encoding="utf-8")[-3000:])
        raise SetupError(name)


def regen():
    GEN.mkdir(parents=True, exist_ok=True)
    # Not --text-only for disasm: D3D, DSOUND, XMV and XPP are linked into the XBE and the game calls them.
    steps = [("xbe_parser", 20, ["--json", GAME / "vexx_analysis.json"]),
             ("disasm", 21, ["--seed-functions", ROOT / "config/seeds.json", "-v"]),
             ("func_id", 26, ["-v"]),
             ("abi_analysis", 28, ["-v"]),
             ("recomp", 30, ["--all", "--split", "250", "--exclude-manual", ROOT / "src/vexx_hooks.c",
                             "--gen-dir", GEN])]
    for name, percent, args in steps:
        progress(percent, "translate")
        run(name, [sys.executable, "-m", f"tools.{name}", XBE, *args], ROOT / "xboxrecomp")


def jobs():
    """One compiler per core, but at most one per GB of free memory."""
    class Status(ctypes.Structure):
        _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [
            (n, ctypes.c_ulonglong) for n in ("total", "free", "tp", "fp", "tv", "fv", "fev")]
    s = Status(length=ctypes.sizeof(Status))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s))
    return max(1, min(os.cpu_count() or 1, s.free >> 30))


def build():
    progress(40, "compile")
    cmake = PY / "cmake/data/bin/cmake.exe"
    ninja = next(PY.glob("**/ninja.exe"))
    cc = (BIN / "x86_64-w64-mingw32-").as_posix()
    run("configure", [cmake, "-S", ROOT, "-B", ROOT / "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                      f"-DCMAKE_MAKE_PROGRAM={ninja.as_posix()}", f"-DCMAKE_C_COMPILER={cc}clang.exe",
                      f"-DCMAKE_CXX_COMPILER={cc}clang++.exe", f"-DCMAKE_RC_COMPILER={cc}windres.exe"], ROOT)

    def on_line(line):
        m = re.match(r"\[(\d+)/(\d+)\]", line)
        if m:
            progress(40 + 59 * int(m[1]) / int(m[2]), "compile")
    run("build", [cmake, "--build", ROOT / "build", "--target", "vexx", "--", "-j", jobs()], ROOT, on_line)


def main(argv):
    if not argv or argv[0] not in ("install", "update", "regen", "build") or (argv[0] == "install") != (len(argv) == 2):
        sys.exit(__doc__)
    LOGS.mkdir(exist_ok=True)
    try:
        if argv[0] == "install":
            extract(argv[1])
        if not DONE.exists():
            raise SetupError("no-game")
        STAMP.unlink(missing_ok=True)
        if argv[0] != "build":
            regen()
        if argv[0] != "regen":
            build()
            version = ROOT / "version.txt"
            STAMP.write_text(version.read_text().strip() if version.exists() else "dev")
            progress(100, "done")
    except SetupError as e:
        print(f"@@ error {e}", flush=True)
        sys.exit(1)
    except OSError as e:
        print(e)
        print(f"@@ error {'disk-full' if e.errno == 28 else 'io'}", flush=True)
        sys.exit(1)


if __name__ == "__main__":
    main(sys.argv[1:])
