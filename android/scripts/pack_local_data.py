#!/usr/bin/env python3
"""Build the private import archive for a matching local Android installation."""
import argparse
import hashlib
import sys
import zipfile
from pathlib import Path

def files(root):
    keys = ["guest_image.bin", "app0/sce_sys/param.sfo"]
    for folder, suffix in (("archive", ".zpsarc"), ("PATCH", ".zpsarc"),
                           ("movie", ".cpk"), ("overlay", ".png")):
        for path in (root / "app0" / folder).rglob("*" + suffix):
            if path.is_file():
                keys.append(path.relative_to(root).as_posix())
    for name in ("app0/archive/battle.zpsarc", "app0/archive/common.zpsarc",
                 "app0/movie/mv_archive.slim.cpk"):
        if name not in keys:
            raise ValueError("Missing required file " + name)
    for name in keys:
        path = root / name
        if path.resolve() != path or not path.is_file() or not 0 < path.stat().st_size < 2**31:
            raise ValueError("Invalid local file " + name)
    return keys

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    base = args.source.resolve()
    keys = files(base)
    target = args.output.resolve()
    if target.exists():
        sys.exit("Output already exists")
    tmp = target.with_suffix(".partial")
    with zipfile.ZipFile(tmp, "x", compression=zipfile.ZIP_STORED, allowZip64=True) as z:
        for name in keys:
            z.write(base / name, name)
    digest = hashlib.sha256()
    with tmp.open('rb') as src:
        for block in iter(lambda: src.read(2**20), b''):
            digest.update(block)
    tmp.rename(target)
    print(f"{digest.hexdigest()} {target.stat().st_size}")

if __name__ == "__main__":
    main()
