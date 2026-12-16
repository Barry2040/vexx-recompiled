"""Read-only access to an original Xbox disc image (XDVDFS).

  python xiso.py list    game.iso
  python xiso.py extract game.iso OUTDIR [NAME ...]   (no NAME = all files)
"""
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
# Game partition start: trimmed xiso first, then full disc dumps.
PARTITIONS = (0, 0x18300000, 0x0FD90000, 0x02080000)


def files(f):
    """Yield (path, absolute offset, size) for every file in the image."""
    for base in PARTITIONS:
        f.seek(base + 32 * SECTOR)
        head = f.read(28)
        if head[:20] == MAGIC:
            break
    else:
        raise ValueError("no XDVDFS game partition found")
    root, size = struct.unpack("<II", head[20:28])
    dirs, seen_dirs = [("", root, size)], set()
    while dirs:
        prefix, sector, size = dirs.pop()
        if not size or sector in seen_dirs:
            continue
        seen_dirs.add(sector)
        f.seek(base + sector * SECTOR)
        table = f.read(size)
        todo, seen = [0], set()
        while todo:
            at = todo.pop()
            if at in seen or at + 14 > len(table):
                continue
            seen.add(at)
            left, right, start, length, attr, n = struct.unpack_from("<HHIIBB", table, at)
            if left == 0xFFFF:  # padding, not an entry
                continue
            todo += [x * 4 for x in (left, right) if x]
            name = table[at + 14:at + 14 + n].decode("latin-1")
            if not name or name in (".", "..") or any(c in name for c in '/\\:\0'):
                raise ValueError(f"unsafe file name in image: {name!r}")
            if attr & 0x10:
                dirs.append((prefix + name + "/", start, length))
            else:
                yield prefix + name, base + start * SECTOR, length


def extract(f, out, offset, size):
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    f.seek(offset)
    with open(out, "wb") as o:
        while size:
            chunk = f.read(min(size, 1 << 20))
            if not chunk:
                raise ValueError(f"image is truncated: {out}")
            o.write(chunk)
            size -= len(chunk)


def main(argv):
    if len(argv) < 2 or argv[0] not in ("list", "extract") or (argv[0] == "extract" and len(argv) < 3):
        sys.exit(__doc__)
    with open(argv[1], "rb") as f:
        entries = sorted(files(f))
        if argv[0] == "list":
            for path, _, size in entries:
                print(f"{size:>12}  {path}")
            return
        want = {n.lower() for n in argv[3:]}
        missing = want - {p.lower() for p, _, _ in entries}
        if missing:
            sys.exit(f"not in image: {', '.join(sorted(missing))}")
        for path, offset, size in entries:
            if not want or path.lower() in want:
                extract(f, os.path.join(argv[2], path), offset, size)
                print(path, size)


if __name__ == "__main__":
    main(sys.argv[1:])
