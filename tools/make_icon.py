#!/usr/bin/env python3
"""Generate the TsfIME icon (assets/tsfime.ico + assets/tsfime-256.png + docs/icon-preview.png).

Design: rounded blue gradient square, white 中 (Chinese input), small AI sparkle.
Pure Pillow, no external assets; re-run to regenerate after design tweaks:
    python tools/make_icon.py
"""
import os
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
DOCS = os.path.join(ROOT, "docs")
S = 1024
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]

FONT_BOLD = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts", "msyhbd.ttc")


def vertical_gradient(size, top, bottom):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    h = size - 1
    for y in range(size):
        t = y / h
        r = int(top[0] + (bottom[0] - top[0]) * t)
        g = int(top[1] + (bottom[1] - top[1]) * t)
        b = int(top[2] + (bottom[2] - top[2]) * t)
        d.line([(0, y), (size, y)], fill=(r, g, b, 255))
    return img


def make_master():
    margin = 60
    radius = 232
    box = (margin, margin, S - margin, S - margin)

    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle(box, radius=radius, fill=255)

    # Deep blue -> brighter azure gradient.
    bg = vertical_gradient(S, (44, 118, 255), (17, 55, 184))
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    img.paste(bg, (0, 0), mask)

    # Soft diagonal sheen on the top-left, clipped to the rounded square.
    sheen = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sheen)
    sd.ellipse((-360, -520, 660, 330), fill=(255, 255, 255, 46))
    sd.ellipse((520, -360, 1300, 250), fill=(130, 220, 255, 30))
    sheen = sheen.filter(ImageFilter.GaussianBlur(150))
    clipped = Image.composite(sheen, Image.new("RGBA", (S, S), (0, 0, 0, 0)), mask)
    img = Image.alpha_composite(img, clipped)

    d = ImageDraw.Draw(img)

    # 中 — the Chinese input method glyph.
    glyph_size = 640
    font = ImageFont.truetype(FONT_BOLD, glyph_size)
    # Slightly above center so the vertical stroke feels optically centred.
    d.text((S // 2, S // 2 - 8), "中", font=font, fill=(255, 255, 255, 255), anchor="mm")

    # AI sparkle, top-right: a soft four-point star with a faint outer glow.
    def sparkle(cx, cy, R, r, fill):
        pts = []
        import math
        for k in range(8):
            ang = math.pi / 4 * k - math.pi / 2
            rad = R if k % 2 == 0 else r
            pts.append((cx + math.cos(ang) * rad, cy + math.sin(ang) * rad))
        d.polygon(pts, fill=fill)

    # Glow copy first.
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    import math
    for k in range(8):
        pass
    glow_pts = []
    for k in range(8):
        ang = math.pi / 4 * k - math.pi / 2
        rad = 96 if k % 2 == 0 else 28
        glow_pts.append((776 + math.cos(ang) * rad, 238 + math.sin(ang) * rad))
    gd.polygon(glow_pts, fill=(140, 225, 255, 180))
    glow = glow.filter(ImageFilter.GaussianBlur(28))
    img = Image.alpha_composite(img, Image.composite(glow, Image.new("RGBA", (S, S), (0, 0, 0, 0)), mask))
    d = ImageDraw.Draw(img)
    # Main sparkle: white core + light cyan arm.
    sparkle(776, 238, 78, 24, (255, 255, 255, 255))
    sparkle(776, 238, 46, 15, (191, 240, 255, 255))

    # Subtle inner rim (keeps the edge crisp on light and dark taskbars).
    d.rounded_rectangle(box, radius=radius, outline=(255, 255, 255, 46), width=10)
    return img


def main():
    os.makedirs(ASSETS, exist_ok=True)
    os.makedirs(DOCS, exist_ok=True)
    master = make_master()
    master.resize((256, 256), Image.LANCZOS).save(os.path.join(ASSETS, "tsfime-256.png"))

    # Multi-resolution ICO. Render each size from the 1024 master for crisp small glyphs.
    frames = [master.resize((n, n), Image.LANCZOS) for n in SIZES]
    ico_path = os.path.join(ASSETS, "tsfime.ico")
    frames[-1].save(ico_path, format="ICO", sizes=[(n, n) for n in SIZES], append_images=frames[:-1])

    # Preview sheet: one row on light, one on dark, actual pixel sizes up to 128.
    preview_sizes = [16, 24, 32, 48, 64, 128]
    pad = 18
    width = sum(preview_sizes) + pad * (len(preview_sizes) + 1) + 256 + pad
    height = 256 * 2 + 24
    sheet = Image.new("RGB", (width, height), (245, 247, 250))
    sd = ImageDraw.Draw(sheet)
    # right half dark strip for contrast
    sd.rectangle([0, height // 2, width, height], fill=(24, 26, 32))
    for center_y in (134, 400):
        x = pad
        for n in preview_sizes:
            im = master.resize((n, n), Image.LANCZOS)
            sheet.paste(im, (x, center_y - n // 2), im)
            x += n + pad
        im192 = master.resize((192, 192), Image.LANCZOS)
        sheet.paste(im192, (x + 10, center_y - 96), im192)
    sheet.save(os.path.join(DOCS, "icon-preview.png"))
    print("wrote", ico_path, "and", os.path.join(DOCS, "icon-preview.png"))


if __name__ == "__main__":
    main()