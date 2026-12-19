"""Draws docs/progress-de.png and docs/progress-en.png: how far VEXX has been played and runs well.

Edit STAGES when a part of the game has been tested, then run this script. Needs Pillow and Segoe UI (Windows).
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
W, H, BG, TEXT, QUIET, MOON, OPEN, LINE = 1800, 392, "#05080E", "#E3E9ED", "#A3B0BA", "#76C6D6", "#101A26", "#2B3946"

# (German name, English name, share tested: 1 tested, 0.5 partly tested, 0 open)
STAGES = [
    ("Tutorial", "Tutorial", 1),
    ("Rift Hub", "Rift Hub", 1),
    ("Welt 1\nTimberdale", "World 1\nTimberdale", 0.5),
    ("Welt 2", "World 2", 0),
    ("Welt 3", "World 3", 0),
    ("Welt 4", "World 4", 0),
    ("Welt 5", "World 5", 0),
    ("Welt 6", "World 6", 0),
]
TEXTS = {
    "de": ("Spielfortschritt", "von 8 Abschnitten getestet, dort läuft es flüssig mit 60 FPS",
           ("getestet", "teilweise getestet", "offen")),
    "en": ("Game progress", "of 8 parts tested, running smoothly at 60 FPS there",
           ("tested", "partly tested", "open")),
}


def font(name, size):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}.ttf", size)


def draw(lang):
    title, summary, legend = TEXTS[lang]
    done = sum(s[2] for s in STAGES)
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)
    d.text((60, 40), title, font=font("segoeuib", 52), fill=TEXT)
    count = f"{done:g}".replace(".", "," if lang == "de" else ".")
    d.text((W - 60, 44), f"{round(100 * done / len(STAGES))} %", font=font("segoeuib", 48), fill=MOON, anchor="ra")
    d.text((60, 112), f"{count} {summary}", font=font("segoeui", 32), fill=QUIET)

    x0, y0, gap, h = 60, 180, 12, 44
    w = (W - 2 * x0 - gap * (len(STAGES) - 1)) / len(STAGES)
    for i, stage in enumerate(STAGES):
        x = x0 + i * (w + gap)
        d.rounded_rectangle((x, y0, x + w, y0 + h), 10, fill=OPEN, outline=LINE, width=2)
        if stage[2]:
            d.rounded_rectangle((x, y0, x + w * stage[2], y0 + h), 10, fill=MOON)
        name = stage[0 if lang == "de" else 1]
        d.multiline_text((x + w / 2, y0 + h + 16), name, font=font("segoeui", 26), fill=TEXT if stage[2] else QUIET,
                         anchor="ma", align="center", spacing=4)

    x = 60
    for share, label in zip((1, 0.5, 0), legend):
        d.rounded_rectangle((x, H - 34, x + 40, H - 14), 5, fill=OPEN, outline=LINE, width=2)
        if share:
            d.rounded_rectangle((x, H - 34, x + 40 * share, H - 14), 5, fill=MOON)
        d.text((x + 52, H - 24), label, font=font("segoeui", 24), fill=QUIET, anchor="lm")
        x += 52 + d.textlength(label, font=font("segoeui", 24)) + 48
    img.save(ROOT / f"docs/progress-{lang}.png", optimize=True)


for lang in TEXTS:
    draw(lang)
