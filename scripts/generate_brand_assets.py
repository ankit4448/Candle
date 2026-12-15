#!/usr/bin/env python3
"""Generate platform icons from the official MakeDIY logo in branding/."""

from pathlib import Path
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "branding" / "MakeDIY-Original.png.png"
IMAGE_DIR = ROOT / "src" / "candle" / "images"
ICO_PATH = IMAGE_DIR / "MakeDIY.ico"
ICNS_PATH = IMAGE_DIR / "MakeDIY.icns"
LINUX_ICON = ROOT / "deploy" / "linux" / "usr" / "share" / "pixmaps" / "MakeDIY.png"


def square_icon(logo: Image.Image, size: int) -> Image.Image:
    """Fit the complete logo on a white square without cropping or redrawing it."""
    canvas = Image.new("RGBA", (size, size), (255, 255, 255, 255))
    margin = max(1, round(size * 0.06))
    fitted = logo.copy()
    fitted.thumbnail((size - 2 * margin, size - 2 * margin), Image.Resampling.LANCZOS)
    x = (size - fitted.width) // 2
    y = (size - fitted.height) // 2
    canvas.alpha_composite(fitted, (x, y))
    return canvas


def make_macos_icon(logo: Image.Image) -> None:
    """Build the standard .icns asset using macOS iconutil."""
    iconutil = Path("/usr/bin/iconutil")
    if not iconutil.exists():
        raise RuntimeError("macOS iconutil was not found; cannot create MakeDIY.icns")

    sizes = [
        ("icon_16x16.png", 16),
        ("icon_16x16@2x.png", 32),
        ("icon_32x32.png", 32),
        ("icon_32x32@2x.png", 64),
        ("icon_128x128.png", 128),
        ("icon_128x128@2x.png", 256),
        ("icon_256x256.png", 256),
        ("icon_256x256@2x.png", 512),
        ("icon_512x512.png", 512),
        ("icon_512x512@2x.png", 1024),
    ]

    with tempfile.TemporaryDirectory(prefix="makediy-icon-") as temp_dir:
        iconset = Path(temp_dir) / "MakeDIY.iconset"
        iconset.mkdir()
        for filename, size in sizes:
            square_icon(logo, size).save(iconset / filename, format="PNG")
        subprocess.run(
            [str(iconutil), "-c", "icns", "-o", str(ICNS_PATH), str(iconset)],
            check=True,
        )


def main() -> int:
    if not SOURCE.is_file():
        print(f"Official logo not found: {SOURCE}", file=sys.stderr)
        return 2

    IMAGE_DIR.mkdir(parents=True, exist_ok=True)
    LINUX_ICON.parent.mkdir(parents=True, exist_ok=True)

    try:
        with Image.open(SOURCE) as source_image:
            source_image.load()
            if source_image.width < 1 or source_image.height < 1:
                raise ValueError("The logo image has invalid dimensions.")
            logo = source_image.convert("RGBA")

        # Windows executable/resource icon with multiple embedded resolutions.
        square_icon(logo, 256).save(
            ICO_PATH,
            format="ICO",
            sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)],
        )

        # Linux desktop launcher icon.
        square_icon(logo, 256).save(LINUX_ICON, format="PNG", optimize=True)

        # Create the Apple bundle icon on macOS build hosts.
        if sys.platform == "darwin":
            make_macos_icon(logo)

    except Exception as exc:
        print(f"MakeDIY icon generation failed: {exc}", file=sys.stderr)
        return 1

    print(f"Generated Windows/Linux icons from {SOURCE.name}")
    if sys.platform == "darwin":
        print(f"Generated macOS icon: {ICNS_PATH}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
