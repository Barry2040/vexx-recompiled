"""Assembles what players get: dist/VEXX-Launcher-VERSION/ and the same as a .zip.

  python tools/package.py VERSION

Only files named here go in. Nothing that comes from the game may: no ISO, no game/,
no src/recomp/gen, no built vexx.exe. The check at the end stops the build otherwise.
"""
import io
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILES = ["VEXX Launcher.exe", "LICENSE", "CMakeLists.txt", "config/seeds.json", "config/us.json", "src/main.c", "src/recomp_manual.c",
         "src/vexx_hooks.c", "src/vexx_d3d11.c", "src/vexx_d3d11.h", "src/vexx_overlay.c", "src/vexx_input.c", "src/vexx_input.h", "src/vexx_state.c", "src/vexx_state.h",
         "tools/setup.py", "tools/xiso.py", "patches/xboxrecomp.patch"]
TOOLKIT = ["CMakeLists.txt", "LICENSE", "LICENSES", "NOTICE", "README.md", "cmake", "include", "src", "templates", "tests/d3d8_smoke", "tools"]
FORBIDDEN = {".iso", ".xbe", ".tre", ".xmv", ".bmp", ".pdb", ".log", ".vxs"}


def main(version):
    out = ROOT / "dist" / f"VEXX-Launcher-{version}"
    if out.exists():
        sys.exit(f"{out} exists already")
    for name in FILES:
        (out / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / name, out / name)
    shutil.copy2(ROOT / "docs/PAKET.md", out / "README.md")
    (out / "version.txt").write_text(version)

    # The toolkit as committed plus our patch, so none of its output files come along.
    git = ["git", "-C", str(ROOT / "xboxrecomp")]
    if subprocess.run([*git, "diff"], capture_output=True, check=True).stdout != (ROOT / "patches/xboxrecomp.patch").read_bytes():
        sys.exit("patches/xboxrecomp.patch is out of date")
    tar = subprocess.run([*git, "-c", "core.autocrlf=false", "archive", "HEAD", *TOOLKIT, ":(exclude)tools/conformance"], capture_output=True, check=True).stdout
    with tarfile.open(fileobj=io.BytesIO(tar)) as t:
        t.extractall(out / "xboxrecomp", filter="data")
    changed = subprocess.run([*git, "diff", "--name-only"], capture_output=True, check=True, text=True).stdout.split()
    for name in changed:
        shutil.copy2(ROOT / "xboxrecomp" / name, out / "xboxrecomp" / name)

    bad = [p for p in out.rglob("*") if p.suffix.lower() in FORBIDDEN or p.name == "vexx.exe" or p.parent.name == "gen"]
    if bad:
        sys.exit(f"must not be published: {bad}")
    print(shutil.make_archive(str(out), "zip", out.parent, out.name))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
