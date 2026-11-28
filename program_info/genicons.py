#!/usr/bin/env python
"""Regenerate every Dvarc Launcher icon from the master PNG.

The master image is ``DvarcLauncher.png`` at the repository root. Run:

    python -m pip install pillow
    python program_info/genicons.py

This is a Windows friendly alternative to ``genicons.sh`` (which needs
Inkscape, icotool, iconutil and oxipng). The generated files are committed, so
the build never needs Pillow.
"""

from __future__ import annotations

import base64
import io
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
INFO = ROOT / "program_info"
SOURCE = ROOT / "DvarcLauncher.png"
APP_ID = "org.dvarc.DvarcLauncher"

MASTER_SIZE = 1024
ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)
ICNS_SIZES = (16, 32, 64, 128, 256, 512, 1024)

SVG_TARGETS = (
    INFO / f"{APP_ID}.svg",
    INFO / f"{APP_ID}.bigsur.svg",
    INFO / f"{APP_ID}.logo.svg",
    INFO / f"{APP_ID}.logo-darkmode.svg",
    INFO / f"{APP_ID}.logo.source.svg",
    INFO / f"{APP_ID}.Source.svg",
    INFO / f"{APP_ID}.Social.svg",
    INFO / "dvarclauncher-monochrome.Source.svg",
    ROOT / "launcher" / "resources" / "multimc" / "scalable" / "launcher.svg",
    INFO / "DvarcLauncher.icon" / "Assets" / "block.svg",
    INFO / "DvarcLauncher.icon" / "Assets" / "rainbow.svg",
)


def resize(master: Image.Image, size: int) -> Image.Image:
    return master.resize((size, size), Image.LANCZOS)


def write_svg(target: Path, image: Image.Image, *, view: str = "512") -> None:
    buffer = io.BytesIO()
    image.save(buffer, format="PNG", optimize=True)
    payload = base64.b64encode(buffer.getvalue()).decode("ascii")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
        f'width="{view}" height="{view}" viewBox="0 0 {view} {view}">\n'
        "  <title>Dvarc Launcher</title>\n"
        f'  <image width="{view}" height="{view}" xlink:href="data:image/png;base64,{payload}"/>\n'
        "</svg>\n",
        encoding="utf-8",
    )


def main() -> int:
    if not SOURCE.is_file():
        raise SystemExit(f"missing master image: {SOURCE}")

    master = Image.open(SOURCE).convert("RGBA")
    if master.size != (MASTER_SIZE, MASTER_SIZE):
        master = master.resize((MASTER_SIZE, MASTER_SIZE), Image.LANCZOS)

    # Runtime icon embedded in the .qrc (window, About dialog, shortcuts).
    resize(master, 512).save(INFO / f"{APP_ID}.png", optimize=True)
    # Linux hicolor icon.
    resize(master, 256).save(INFO / f"{APP_ID}_256.png", optimize=True)

    # Windows executable and NSIS installer icon.
    master.save(INFO / "dvarclauncher.ico", sizes=[(size, size) for size in ICO_SIZES])

    # macOS bundle icon.
    master.save(
        INFO / "dvarclauncher.icns",
        append_images=[resize(master, size) for size in ICNS_SIZES],
    )

    # Every SVG in the tree embeds the raster logo, so they all become wrappers.
    for target in SVG_TARGETS:
        write_svg(target, resize(master, 512))

    # Stray copy at program_info/ previously held the old logo.
    master.save(INFO / "wz7zp5917x8f1.png", optimize=True)

    print(f"regenerated branding from {SOURCE}")
    print(f"  PNG      {APP_ID}.png, {APP_ID}_256.png")
    print(f"  Windows  dvarclauncher.ico ({', '.join(map(str, ICO_SIZES))})")
    print(f"  macOS    dvarclauncher.icns ({', '.join(map(str, ICNS_SIZES))})")
    print(f"  SVG      {len(SVG_TARGETS)} files")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
