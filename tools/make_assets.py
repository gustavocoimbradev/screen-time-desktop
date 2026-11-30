"""Generates the app icon (.ico) and installer bitmaps. Run: python3 tools/make_assets.py"""
from PIL import Image, ImageDraw
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
A, B = (0x22, 0x26, 0x2E), (0x3A, 0x3F, 0x4C)   # neutral graphite

def gradient(w, h):
    g = Image.new("RGB", (w, h))
    px = g.load()
    for y in range(h):
        for x in range(w):
            t = (x / max(w - 1, 1) * 0.55 + (1 - y / max(h - 1, 1)) * 0.45)
            px[x, y] = tuple(int(A[i] + (B[i] - A[i]) * t) for i in range(3))
    return g

def logo(size, bold=False):
    """Monitor with a clock on the screen: 'screen time'."""
    S = 512
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, S - 1, S - 1], radius=int(S * 0.28), fill=255)
    img.paste(gradient(S, S), (0, 0), mask)
    d = ImageDraw.Draw(img)
    W = (255, 255, 255, 255)
    # screen
    sx0, sy0, sx1, sy1 = S * 0.17, S * 0.20, S * 0.83, S * 0.66
    d.rounded_rectangle([sx0, sy0, sx1, sy1], radius=S * 0.07, fill=W)
    # stand
    d.rounded_rectangle([S * 0.455, sy1 - 2, S * 0.545, S * 0.76], radius=S * 0.01, fill=W)
    d.rounded_rectangle([S * 0.34, S * 0.745, S * 0.66, S * 0.80], radius=S * 0.028, fill=W)
    # clock on the screen
    cx, cy, r = S * 0.5, (sy0 + sy1) / 2, S * (0.155 if bold else 0.145)
    acc = (0x22, 0x26, 0x2E, 255)
    t = S * (0.045 if bold else 0.036)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=acc, width=int(t))
    hw = t * 0.5
    d.line([cx, cy, cx, cy - r * 0.62], fill=acc, width=int(t)); d.ellipse([cx - hw, cy - r * 0.62 - hw, cx + hw, cy - r * 0.62 + hw], fill=acc)
    d.line([cx, cy, cx + r * 0.48, cy + r * 0.12], fill=acc, width=int(t)); d.ellipse([cx + r * 0.48 - hw, cy + r * 0.12 - hw, cx + r * 0.48 + hw, cy + r * 0.12 + hw], fill=acc)
    d.ellipse([cx - hw * 1.2, cy - hw * 1.2, cx + hw * 1.2, cy + hw * 1.2], fill=acc)
    return img.resize((size, size), Image.LANCZOS)

sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
imgs = [logo(s, bold=s <= 24) for s in sizes]
imgs[-1].save(os.path.join(ROOT, "res", "app.ico"), sizes=[(s, s) for s in sizes], append_images=imgs[:-1])
imgs[-1].save(os.path.join(ROOT, "res", "logo256.png"))

# installer welcome (164x314) and header (150x57) bitmaps
w, h = 164, 314
wel = gradient(w, h).convert("RGBA")
lg = logo(84)
wel.alpha_composite(Image.new("RGBA", (w, h), (0, 0, 0, 0)))
ov = Image.new("RGBA", (w, h), (0, 0, 0, 0))
ImageDraw.Draw(ov).rounded_rectangle([w // 2 - 50, 60, w // 2 + 50, 160], radius=30, fill=(255, 255, 255, 40))
wel.alpha_composite(ov)
wel.alpha_composite(lg, ((w - 84) // 2, 68))
wel.convert("RGB").save(os.path.join(ROOT, "installer", "welcome.bmp"))
hd = Image.new("RGB", (150, 57), (255, 255, 255))
hd.paste(logo(40), (100, 8), logo(40))
hd.save(os.path.join(ROOT, "installer", "header.bmp"))
print("ok")
