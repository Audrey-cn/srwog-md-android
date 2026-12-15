#!/usr/bin/env python3
"""Check the Android release boundary; never writes or publishes the APK."""
import argparse
from pathlib import Path, PurePosixPath
import re
import sys
from zipfile import BadZipFile, ZipFile


class ArtifactError(ValueError):
    pass


KEEP_CLASSES = ("dev.wie.ps4recomp.MainActivity", "org.libsdl.app.SDLActivity")
REQUIRED_NATIVE = {"lib/arm64-v8a/libmain.so", "lib/arm64-v8a/libSDL3.so"}
FORBIDDEN_PAYLOAD = re.compile(
    r"(?:^|/)(?:app0|sce_sys|guest_image\.bin|eboot\.bin|icon0\.png)(?:/|$)"
    r"|\.(?:elf|prx|pkg|zpsarc|psarc|rif|pfs)$", re.IGNORECASE
)


def verify_apk(apk, mapping, *, java_only=False):
    with ZipFile(apk) as archive:
        names = set()
        for entry in archive.infolist():
            if entry.is_dir():
                continue
            name = entry.filename
            path = PurePosixPath(name)
            if name in names or path.is_absolute() or "\\" in name or ".." in path.parts:
                raise ArtifactError(f"invalid APK member: {name}")
            if name.startswith("assets/") or FORBIDDEN_PAYLOAD.search(name):
                raise ArtifactError(f"APK contains a forbidden asset or BYOG payload: {name}")
            if name.startswith("lib/") and not re.fullmatch(r"lib/arm64-v8a/[^/]+\.so", name):
                raise ArtifactError(f"unexpected native APK member: {name}")
            names.add(name)
        mandatory = {"AndroidManifest.xml", "resources.arsc", "classes.dex"}
        if not mandatory <= names or any(archive.getinfo(n).file_size == 0 for n in mandatory):
            raise ArtifactError("APK is missing a nonempty manifest, resource table, or DEX")
        # Only the hosted Java-shell lane is game-independent. The local
        # libmain.so contains translated machine code and must never be shared.
        if java_only:
            if any(name.startswith("lib/") for name in names):
                raise ArtifactError("the hosted Java-shell APK contains native libraries")
            if any(name.startswith("META-INF/") and name.upper().endswith((".RSA", ".DSA", ".EC", ".SF"))
                   for name in names):
                raise ArtifactError("the hosted Java-shell APK has a v1 signature")
            # APK signing-block magic ends immediately before the central
            # directory. Inspect only this fixed trailer, not the entire APK.
            archive.fp.seek(max(0, archive.start_dir - 16))
            if archive.fp.read(16) == b"APK Sig Block 42":
                raise ArtifactError("the hosted Java-shell APK has a signing block")
        elif not REQUIRED_NATIVE <= names or any(archive.getinfo(n).file_size == 0 for n in REQUIRED_NATIVE):
            raise ArtifactError("the local release is missing libmain.so or libSDL3.so")

    lines = set(Path(mapping).read_text(encoding="utf-8").splitlines())
    if not any(line.startswith("# compiler: R8") for line in lines):
        raise ArtifactError("R8 compiler metadata is missing")
    for name in KEEP_CLASSES:
        if f"{name} -> {name}:" not in lines:
            raise ArtifactError(f"missing unrenamed JNI class in R8 mapping: {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--java-only", action="store_true")
    parser.add_argument("apk", type=Path)
    parser.add_argument("mapping", type=Path)
    args = parser.parse_args()
    try:
        verify_apk(args.apk, args.mapping, java_only=args.java_only)
    except (ArtifactError, OSError, BadZipFile, UnicodeError) as error:
        print(f"Android release gate failed: {error}", file=sys.stderr)
        return 1
    print("Android release gate passed (APK contents and R8 JNI class names).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
