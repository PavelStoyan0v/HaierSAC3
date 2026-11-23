"""Generate Haier AquaLink PNG icons from docs/manual/aqualink-logo.svg."""
from pathlib import Path
import subprocess
import tempfile
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
SVG_PATH = ROOT / "docs" / "manual" / "aqualink-logo.svg"


def rasterize_trimmed_svg(render_px: int = 1024) -> Image.Image:
    with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as tmp:
        tmp_path = Path(tmp.name)
    try:
        subprocess.run(
            ["rsvg-convert", "-w", str(render_px), "-h", str(render_px), str(SVG_PATH), "-o", str(tmp_path)],
            check=True,
        )
        img = Image.open(tmp_path).convert("RGBA")
        bbox = img.getbbox()
        if not bbox:
            raise ValueError("SVG rendered empty")
        return img.crop(bbox)
    finally:
        tmp_path.unlink(missing_ok=True)


def compose_icon(logo: Image.Image, size: int, width_fraction: float, background: str | None, rounded: bool) -> Image.Image:
    if background is None:
        canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    else:
        canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0) if rounded else background)
        if rounded:
            draw = ImageDraw.Draw(canvas)
            draw.rounded_rectangle([0, 0, size - 1, size - 1], radius=int(size * 0.21), fill=background)

    target_w = max(1, int(round(size * width_fraction)))
    scale = target_w / logo.width
    target_h = max(1, int(round(logo.height * scale)))
    # Ensure height also fits with generous margin
    max_h = int(round(size * width_fraction))
    if target_h > max_h:
        scale = max_h / logo.height
        target_h = max_h
        target_w = max(1, int(round(logo.width * scale)))

    resized = logo.resize((target_w, target_h), Image.Resampling.LANCZOS)
    x = (size - target_w) // 2
    y = (size - target_h) // 2
    canvas.alpha_composite(resized, (x, y))
    return canvas


def main():
    logo = rasterize_trimmed_svg(1024)

    # Docs / standalone badge PNG (white rounded square, 78% logo width)
    manual_dir = ROOT / "docs" / "manual"
    compose_icon(logo, 512, width_fraction=0.78, background="#ffffff", rounded=True).save(
        manual_dir / "aqualink-logo.png", optimize=True
    )

    # Android legacy launcher mipmaps (white rounded square, 78% width)
    res_dir = ROOT / "android" / "app" / "src" / "main" / "res"
    densities = {
        "mipmap-mdpi": 48,
        "mipmap-hdpi": 72,
        "mipmap-xhdpi": 96,
        "mipmap-xxhdpi": 144,
        "mipmap-xxxhdpi": 192,
    }
    for folder, px in densities.items():
        d = res_dir / folder
        d.mkdir(parents=True, exist_ok=True)
        icon = compose_icon(logo, px, width_fraction=0.78, background="#ffffff", rounded=True)
        icon.save(d / "ic_launcher.png", optimize=True)
        icon.save(d / "ic_launcher_round.png", optimize=True)

    # Android adaptive icon foreground (transparent bg, 56% width so all corners stay
    # comfortably inside Android's 66% safe circle on Samsung squircle / Pixel circle masks)
    fg_dir = res_dir / "drawable-nodpi"
    fg_dir.mkdir(parents=True, exist_ok=True)
    compose_icon(logo, 432, width_fraction=0.56, background=None, rounded=False).save(
        fg_dir / "ic_launcher_foreground.png", optimize=True
    )

    print("Generated Haier AquaLink icons from docs/manual/aqualink-logo.svg.")


if __name__ == "__main__":
    main()
