#!/usr/bin/env python3
"""Generate Android launcher mipmap resources from a local BYOG icon image.

Pure build utility — contains no game assets. Outputs standard Android mipmap
densities (`ic_launcher.png` and `ic_launcher_round.png`) into `--out`.
"""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys

DENSITIES = (
    ("mipmap-mdpi", 48),
    ("mipmap-hdpi", 72),
    ("mipmap-xhdpi", 96),
    ("mipmap-xxhdpi", 144),
    ("mipmap-xxxhdpi", 192),
)


def _generate_with_pillow(src: Path, out: Path) -> None:
    from PIL import Image, ImageDraw

    with Image.open(src) as img:
        base = img.convert("RGBA")
        # Center-crop to square if the source image is not 1:1.
        w, h = base.size
        if w != h:
            side = min(w, h)
            left = (w - side) // 2
            top = (h - side) // 2
            base = base.crop((left, top, left + side, top + side))

        for folder, size in DENSITIES:
            target_dir = out / folder
            target_dir.mkdir(parents=True, exist_ok=True)
            resized = base.resize((size, size), Image.Resampling.LANCZOS)
            resized.save(target_dir / "ic_launcher.png", format="PNG", optimize=True)

            # High-res supersampled circular mask for crisp anti-aliased round icon.
            mask_size = size * 4
            mask = Image.new("L", (mask_size, mask_size), 0)
            draw = ImageDraw.Draw(mask)
            draw.ellipse((0, 0, mask_size - 1, mask_size - 1), fill=255)
            mask = mask.resize((size, size), Image.Resampling.LANCZOS)

            round_img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
            round_img.paste(resized, (0, 0), mask)
            round_img.save(target_dir / "ic_launcher_round.png", format="PNG", optimize=True)


def _generate_with_sips(src: Path, out: Path) -> None:
    sips = shutil.which("sips")
    if not sips:
        raise RuntimeError(
            "Pillow (PIL) is not installed and macOS `sips` is unavailable. "
            "Install Pillow (`python3 -m pip install pillow`) to generate BYOG icons."
        )
    for folder, size in DENSITIES:
        target_dir = out / folder
        target_dir.mkdir(parents=True, exist_ok=True)
        square = target_dir / "ic_launcher.png"
        subprocess.run(
            [sips, "-s", "format", "png", "-z", str(size), str(size), str(src), "--out", str(square)],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        shutil.copy2(square, target_dir / "ic_launcher_round.png")


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate Android mipmap icons from a local BYOG image.")
    parser.add_argument("--src", required=True, type=Path, help="Path to local BYOG icon image (e.g. icon0.png)")
    parser.add_argument("--out", required=True, type=Path, help="Output Android res directory")
    args = parser.parse_args()

    if not args.src.is_file():
        print(f"ERROR: BYOG icon source not found: {args.src}", file=sys.stderr)
        return 1

    if args.out.exists():
        shutil.rmtree(args.out)
    args.out.mkdir(parents=True, exist_ok=True)

    try:
        import PIL  # noqa: F401
        _generate_with_pillow(args.src, args.out)
    except ImportError:
        _generate_with_sips(args.src, args.out)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
