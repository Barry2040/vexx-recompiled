"""Builds VEXX from the player's own disc image, or from the folder with its files.

  python tools/setup.py install COPY       unpack, translate, compile
  python tools/setup.py update             translate and compile with the files already unpacked
  python tools/setup.py prepare [COPY]     only what is missing for this version and this copy
  python tools/setup.py regen | build      one half of it (development)

Runs with the Python of toolchain/llvm-mingw; capstone, cmake and ninja are in toolchain/py.
The launcher reads lines starting with "@@": "@@ PERCENT STEP" and "@@ error CODE".
"""
import contextlib
import ctypes
import hashlib
import json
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
REGION = ROOT / "src/recomp/region"
# The sources hold addresses of exactly this executable, the European one.
XBE_SHA256 = "7d321c2d7248f23c552d056c49a41a3665f51d415c25ca853c05358df0272da1"
# Other builds of the game: where each of those addresses is in them.
OTHER_BUILDS = [ROOT / "config/us.json"]
# The files with addresses in them; for another build, copies with its addresses go to REGION.
ADDRESSED = ["src/main.c", "src/vexx_hooks.c", "src/vexx_overlay.c", "config/seeds.json"]


class SetupError(Exception):
    """args[0] is a code the launcher translates."""


def builds():
    """{sha256 of default.xbe: {European address: its address in that build}}; {} for the European one."""
    known = {XBE_SHA256: {}}
    for path in OTHER_BUILDS:
        doc = json.loads(path.read_text(encoding="utf-8"))
        known[doc["xbe_sha256"]] = {int(k, 16): int(v, 16) for k, v in doc["addresses"].items()}
    return known


ADDRESS = re.compile(r"\b(0x|sub_)([0-9A-Fa-f]{8})(?![0-9A-Fa-f])")


def readdress(text, table, name):
    """text with every European address in it replaced; stops at one the table does not know."""
    def swap(m):
        value = int(m[2], 16)
        if value in table:
            return f"{m[1]}{table[value]:08X}"
        if 0x10000 <= value < 0x262000:      # code or data of the game
            raise SystemExit(f"{name}: {m[0]} has no counterpart in the address table")
        return m[0]
    return ADDRESS.sub(swap, text)


def write_region(table):
    """Copies of ADDRESSED for another build, or none for the European one."""
    shutil.rmtree(REGION, ignore_errors=True)
    if not table:
        return
    REGION.mkdir(parents=True)
    used = set()
    for name in ADDRESSED:
        text = (ROOT / name).read_text(encoding="utf-8")
        used |= {int(m[2], 16) for m in ADDRESS.finditer(text)}
        with open(REGION / Path(name).name, "w", encoding="utf-8", newline="") as f:
            f.write(readdress(text, table, name))
    if set(table) - used:
        raise SystemExit("address table has entries no source uses: " + ", ".join(f"0x{a:08X}" for a in sorted(set(table) - used)))


def addresses():
    """The address table for the unpacked game."""
    table = builds().get(hashlib.sha256(XBE.read_bytes()).hexdigest())
    if table is None:
        raise SetupError("not-vexx")
    return table


def progress(percent, step):
    print(f"@@ {percent:.0f} {step}", flush=True)


def current():
    """Whether build/ holds this version, made from the files in game/."""
    return DONE.exists() and STAMP.exists() and (ROOT / "build/vexx.exe").exists() and STAMP.read_text() == version()


def version():
    path = ROOT / "version.txt"
    return path.read_text().strip() if path.exists() else "dev"


def extract(copy, again=True):
    """Fills game/ from a disc image or a folder; again=False: not when the same disc is already there."""
    progress(0, "extract")
    folder = Path(copy).resolve() if os.path.isdir(copy) else None
    try:
        with contextlib.nullcontext() if folder else open(copy, "rb") as f:
            entries = sorted((p.relative_to(folder).as_posix(), p, p.stat().st_size) for p in folder.rglob("*") if p.is_file()
                             ) if folder else sorted(xiso.files(f))
            xbe = next((e for e in entries if e[0].lower() == "default.xbe"), None)
            if not xbe:
                raise SetupError("not-vexx")
            if folder:
                code = xbe[1].read_bytes()
            else:
                f.seek(xbe[1])
                code = f.read(xbe[2])
            if hashlib.sha256(code).hexdigest() not in builds():
                raise SetupError("not-vexx")
            if not again and DONE.exists() and XBE.read_bytes() == code:
                return
            if folder and (GAME == folder or GAME in folder.parents or not any(e[0].lower().endswith(".tre") for e in entries)):
                raise SetupError("bad-iso")     # our own copy, or one without the game's data
            total, done = sum(e[2] for e in entries), 0
            if not DONE.exists() and shutil.disk_usage(ROOT).free < total + 500_000_000:
                raise SetupError("disk-full")
            # Nothing is touched before the image has proved to be the right one.
            STAMP.unlink(missing_ok=True)
            DONE.unlink(missing_ok=True)
            for path, offset, size in entries:
                progress(20 * done / total, "extract")
                if folder:
                    (GAME / path).parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(offset, GAME / path)
                else:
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
    write_region(addresses())
    source = REGION if REGION.exists() else ROOT / "src"
    seeds = REGION / "seeds.json" if REGION.exists() else ROOT / "config/seeds.json"
    # Not --text-only for disasm: D3D, DSOUND, XMV and XPP are linked into the XBE and the game calls them.
    steps = [("xbe_parser", 20, ["--json", GAME / "vexx_analysis.json"]),
             ("disasm", 21, ["--seed-functions", seeds, "-v"]),
             ("func_id", 26, ["-v"]),
             ("abi_analysis", 28, ["-v"]),
             ("recomp", 30, ["--all", "--split", "250", "--exclude-manual", source / "vexx_hooks.c",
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
    # CMake refuses to go on when the folder was moved, or when its last run was cut short.
    cache = ROOT / "build/CMakeCache.txt"
    home = f"CMAKE_HOME_DIRECTORY:INTERNAL={ROOT.as_posix()}\n"
    fresh = ["--fresh"] if cache.exists() and home not in cache.read_text(encoding="utf-8", errors="replace") else []
    run("configure", [cmake, *fresh, "-S", ROOT, "-B", ROOT / "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                      f"-DCMAKE_MAKE_PROGRAM={ninja.as_posix()}", f"-DCMAKE_C_COMPILER={cc}clang.exe",
                      f"-DCMAKE_CXX_COMPILER={cc}clang++.exe", f"-DCMAKE_RC_COMPILER={cc}windres.exe"], ROOT)

    def on_line(line):
        m = re.match(r"\[(\d+)/(\d+)\]", line)
        if m:
            progress(40 + 59 * int(m[1]) / int(m[2]), "compile")
    run("build", [cmake, "--build", ROOT / "build", "--target", "vexx", "--", "-j", jobs()], ROOT, on_line)


def main(argv):
    takes = {"install": (2,), "prepare": (1, 2), "update": (1,), "regen": (1,), "build": (1,)}
    if not argv or len(argv) not in takes.get(argv[0], ()):
        sys.exit(__doc__)
    LOGS.mkdir(exist_ok=True)
    try:
        if len(argv) == 2:
            extract(argv[1], again=argv[0] == "install")
        if argv[0] == "prepare" and current():
            progress(100, "current")
            return
        if not DONE.exists():
            raise SetupError("no-game")
        STAMP.unlink(missing_ok=True)
        if argv[0] != "build":
            regen()
        if argv[0] != "regen":
            build()
            STAMP.write_text(version())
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
