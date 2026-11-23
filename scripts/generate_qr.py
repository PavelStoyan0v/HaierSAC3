"""Generate printable Haier AquaLink setup Wi-Fi QR code (PNG and SVG)."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
from reportlab.graphics.barcode import qrencoder

ROOT = Path(__file__).resolve().parents[1]
OUT_DIR = ROOT / "docs" / "manual"
PAYLOAD = "WIFI:T:WPA;S:aqualink;P:aqualink;;"


def load_font(size: int, bold: bool = False):
    candidates = (
        [
            "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
        ]
        if bold
        else [
            "/usr/share/fonts/TTF/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        ]
    )
    for path in candidates:
        if Path(path).exists():
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()


def make_qr(payload: str):
    qr = qrencoder.QRCode(3, qrencoder.QRErrorCorrectLevel.M)
    qr.addData(payload)
    qr.make()
    return qr


def write_svg(qr, path: Path, scale: int = 12, quiet: int = 4):
    n = qr.getModuleCount()
    size = (n + 2 * quiet) * scale
    rects = []
    for r in range(n):
        for c in range(n):
            if qr.isDark(r, c):
                x = (c + quiet) * scale
                y = (r + quiet) * scale
                rects.append(f'<rect x="{x}" y="{y}" width="{scale}" height="{scale}"/>')
    svg = (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {size} {size}" '
        f'width="{size}" height="{size}" shape-rendering="crispEdges">\n'
        f'<rect width="{size}" height="{size}" fill="#ffffff"/>\n'
        f'<g fill="#0f2433">\n' + "\n".join(rects) + "\n</g>\n</svg>\n"
    )
    path.write_text(svg, encoding="utf-8")


def write_png_card(qr, path: Path):
    n = qr.getModuleCount()
    scale = 14
    quiet = 4
    qr_px = (n + 2 * quiet) * scale
    pad_x = 40
    top_h = 84
    bot_h = 122
    w = qr_px + 2 * pad_x
    h = top_h + qr_px + bot_h

    img = Image.new("RGB", (w, h), "#ffffff")
    draw = ImageDraw.Draw(img)

    # Outer border & header bar
    draw.rectangle([0, 0, w - 1, top_h], fill="#0f2433")
    draw.rectangle([0, 0, w - 1, h - 1], outline="#cbd6df", width=3)

    title_font = load_font(34, bold=True)
    sub_font = load_font(22, bold=True)
    body_font = load_font(20, bold=False)

    title = "Haier AquaLink"
    tb = draw.textbbox((0, 0), title, font=title_font)
    draw.text(((w - (tb[2] - tb[0])) // 2, (top_h - (tb[3] - tb[1])) // 2 - 4), title, fill="#ffffff", font=title_font)

    # Draw QR modules
    ox = pad_x + quiet * scale
    oy = top_h + quiet * scale
    for r in range(n):
        for c in range(n):
            if qr.isDark(r, c):
                x0 = ox + c * scale
                y0 = oy + r * scale
                draw.rectangle([x0, y0, x0 + scale - 1, y0 + scale - 1], fill="#0f2433")

    # Footer instructions
    y_text = top_h + qr_px + 8
    lines = [
        ("Scan to join setup Wi-Fi", sub_font, "#0f2433"),
        ("Wi-Fi: aqualink   |   Password: aqualink", body_font, "#334b5c"),
        ("Setup: http://192.168.4.1   |   LAN: http://aqualink.local", body_font, "#1468a8"),
    ]
    for text, font, color in lines:
        bb = draw.textbbox((0, 0), text, font=font)
        draw.text(((w - (bb[2] - bb[0])) // 2, y_text), text, fill=color, font=font)
        y_text += (bb[3] - bb[1]) + 14

    img.save(path, format="PNG", optimize=True)


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    qr = make_qr(PAYLOAD)
    svg_path = OUT_DIR / "aqualink-setup-qr.svg"
    png_path = OUT_DIR / "aqualink-setup-qr.png"
    write_svg(qr, svg_path)
    write_png_card(qr, png_path)
    print(f"Generated {svg_path} and {png_path} for payload: {PAYLOAD}")


if __name__ == "__main__":
    main()
