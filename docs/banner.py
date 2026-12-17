"""Draws docs/banner.jpg from the launcher's own background. Needs Pillow and Segoe UI (Windows)."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
W, H, TEXT, QUIET, MOON = 2400, 600, "#E3E9ED", "#A3B0BA", "#76C6D6"


def font(name, size):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}.ttf", size)


scene = Image.open(ROOT / "launcher/scene.jpg").convert("RGB")
img = scene.resize((W, W * scene.height // scene.width), Image.LANCZOS).crop((0, 380, W, 380 + H))
d = ImageDraw.Draw(img)
d.text((120, 120), "VEXX Recompiled", font=font("segoeuib", 136), fill=TEXT)
d.text((126, 300), "Das Xbox-Spiel als Windows-Programm,", font=font("segoeui", 50), fill=QUIET)
d.text((126, 362), "gebaut aus deiner eigenen Disc", font=font("segoeui", 50), fill=QUIET)
x = 126
for chip in ("Full HD", "60 FPS", "Direct3D 11", "Controller", "Tastatur"):
    f = font("seguisb", 36)
    w = d.textlength(chip, font=f) + 56
    d.rounded_rectangle((x, 456, x + w, 524), 12, fill="#101A26", outline="#2B3946", width=2)
    d.text((x + w / 2, 489), chip, font=f, fill=MOON, anchor="mm")
    x += w + 20
img.save(ROOT / "docs/banner.jpg", quality=90)
