# Dvarc Launcher Program Info

This folder contains the branding assets and metadata for Dvarc Launcher:

- application name, logo and general branding
- URLs and API endpoints
- desktop entry, installer and default config templates

## Logo

The master image is `../DvarcLauncher.png` (1024×1024, transparent background). Every
platform asset is generated from it, so the logo only has to be edited in one place.

On Windows, with Pillow installed:

```bash
python -m pip install pillow
python genicons.py
```

On Linux/macOS, `genicons.sh` does the same through Inkscape, icotool/iconutil and oxipng.
Both scripts read the same `org.dvarc.DvarcLauncher.svg` wrapper, which embeds the raster
master.

Generated files:

| File | Purpose |
|---|---|
| `org.dvarc.DvarcLauncher.png` | runtime icon (window, About, shortcuts) |
| `org.dvarc.DvarcLauncher_256.png` | Linux hicolor icon |
| `dvarclauncher.ico` | Windows executable and installer |
| `dvarclauncher.icns` | macOS bundle |
| `org.dvarc.DvarcLauncher*.svg` | scalable wrappers used by packaging |

The remaining SVG files (`*.Source.svg`, `DvarcLauncher.icon/Assets/*.svg`,
`launcher/resources/multimc/scalable/launcher.svg`, `wz7zp5917x8f1.png`) are legacy
Prism assets kept for compatibility; they are regenerated with the Dvarc logo as well.
