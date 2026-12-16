"""Draws launcher/scene.jpg, the launcher's background: a moon behind claws of rock.

Own drawing in the mood of the game's menu; nothing in it comes from the game.
Needs Pillow and NumPy. Run it again only to change the picture."""
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

S = 2                       # pixels per unit of the 960 x 600 window
W, H = 960 * S, 600 * S
PAGE = np.array([4, 7, 13], float)      # the window's background, #04070D
rng = np.random.default_rng(7)


def noise(cells, octaves=5, power=0.55):
    """Cloudy noise, 0..1."""
    out = np.zeros((H, W))
    for o in range(octaves):
        n = cells * 2 ** o
        small = Image.fromarray((rng.random((n * H // W + 2, n + 2)) * 255).astype("uint8"))
        out += np.asarray(small.resize((W, H), Image.BICUBIC), float) / 255 * power ** o
    return (out - out.min()) / (out.max() - out.min())


def ramp(t, stops):
    t = np.clip(t, 0, 1)
    xs = [s[0] for s in stops]
    return np.stack([np.interp(t, xs, [s[1][c] for s in stops]) for c in range(3)], -1)


y, x = np.mgrid[0:H, 0:W] / S
img = np.tile(PAGE, (H, W, 1))

# Moon: bright where the light falls in from the right, weathered, dark towards the left edge.
CX, CY, R = 724, 188, 244
d = np.hypot(x - CX, y - CY) / R
light = 1 - np.hypot(x - CX - 40, y - CY - 50) / (R * 1.35)
stain, fine = noise(7), noise(48, 4, 0.8)
tone = 0.10 + 0.80 * light + 0.42 * (stain - 0.5) + 0.34 * (fine - 0.5)
for cx, cy, r in ((636, 92, 38), (828, 70, 26), (592, 208, 24), (700, 40, 18), (862, 170, 34), (760, 128, 14), (664, 170, 11)):
    c = np.hypot(x - cx, (y - cy) * 1.08) / r
    facing = (np.clip((cx - x) / r, -1, 1) * 0.8 + np.clip((cy - y) / r, -1, 1) * 0.6) * np.exp(-((c - 0.95) / 0.22) ** 2)
    tone += 0.11 * facing - 0.07 * np.clip(1 - c ** 4, 0, 1)
moon = ramp(tone, [(0, (5, 26, 44)), (0.3, (14, 74, 98)), (0.55, (38, 132, 154)), (0.8, (118, 198, 214)), (1, (214, 242, 246))])
moon *= (1 - 0.35 * np.clip(d, 0, 1) ** 5)[..., None]
edge = np.clip((1 - d) * R * S / 1.5, 0, 1)[..., None]
halo = np.exp(-np.clip(d - 1, 0, None) * 11)[..., None] * 0.30 * (d >= 1)[..., None]
img = img * (1 - halo) + np.array([20, 84, 112]) * halo
img = img * (1 - edge) + moon * edge
pic = Image.fromarray(img.clip(0, 255).astype("uint8"))


def curve(p0, p1, p2, n=9):
    return [tuple((1 - t) ** 2 * a + 2 * t * (1 - t) * b + t * t * c for a, b, c in zip(p0, p1, p2))
            for t in np.linspace(0, 1, n)]


def horn(draw, base, bend, tip, width, dark, lit):
    """A claw of rock in flat facets: a dark side and one that catches the moon."""
    mid = curve(base, bend, tip)
    left, right = [], []
    for i, (px, py) in enumerate(mid):
        a, b = mid[max(i - 1, 0)], mid[min(i + 1, len(mid) - 1)]
        n = math.hypot(b[0] - a[0], b[1] - a[1]) or 1
        w = width * (1 - i / (len(mid) - 1)) ** 0.75 / 2
        nx, ny = -(b[1] - a[1]) / n * w, (b[0] - a[0]) / n * w
        left.append((px + nx, py + ny))
        right.append((px - nx, py - ny))
    for i in range(len(mid) - 1):
        for side, color in ((left, dark), (right, lit)):
            k = 1 - 0.45 * (1 - i / len(mid)) + 0.10 * ((i * 7) % 3 - 1)
            for tri in ((side[i], side[i + 1], mid[i]), (mid[i], mid[i + 1], side[i + 1])):
                draw.polygon([(a * S, b * S) for a, b in tri], fill=tuple(int(c * k) for c in color))
                k *= 0.90


def rock(draw, top, color):
    """A body of rock from the outline `top` down to the bottom edge, darker with depth."""
    for (x0, y0), (x1, y1) in zip(top, top[1:]):
        rows = [0, 34, 84, 170, 420]
        for j in range(len(rows) - 1):
            jit = 10 if j else 0
            q = [(x0 + jit, y0 + rows[j]), (x1 + jit, y1 + rows[j]), (x1 + 10, y1 + rows[j + 1]), (x0 + 10, y0 + rows[j + 1])]
            for tri, k in (((q[0], q[1], q[2]), 1.0), ((q[0], q[2], q[3]), 0.82)):
                k *= (1.0, 0.62, 0.40, 0.28)[j] * (0.9 + 0.2 * rng.random())
                draw.polygon([(a * S, b * S) for a, b in tri], fill=tuple(int(max(c * k, p)) for c, p in zip(color, PAGE)))


NAVY, BLUE = (6, 20, 44), (15, 44, 78)
MOSS, BONE = (13, 38, 48), (52, 92, 92)
d1 = ImageDraw.Draw(pic)
# Far claws, hanging in from the right.
horn(d1, (1010, 40), (900, 10), (800, 78), 74, NAVY, BLUE)
horn(d1, (1020, 190), (916, 120), (846, 190), 78, NAVY, BLUE)
# The claws of the perch, then the perch in front of their roots.
horn(d1, (604, 462), (514, 384), (560, 262), 66, MOSS, BONE)
horn(d1, (676, 430), (600, 368), (632, 276), 54, MOSS, BONE)
horn(d1, (556, 560), (466, 478), (500, 364), 60, NAVY, BLUE)
horn(d1, (892, 384), (936, 280), (890, 206), 62, MOSS, BONE)
rock(d1, [(448, 640), (500, 520), (548, 430), (604, 372), (668, 350), (736, 356), (802, 340), (866, 306), (920, 262), (990, 230)], (17, 50, 80))
pic = pic.filter(ImageFilter.GaussianBlur(0.6))

# Calm ground: the left for the menu, the lower right for the key list.
img = np.asarray(pic, float)
calm = np.clip((500 - x) / 60, 0, 1)
low = np.clip((y - 352) / 70, 0, 1) * np.clip((x - 560) / 70, 0, 1) * 0.72
low = np.maximum(low, np.clip((y - 470) / 110, 0, 1) * 0.9)
k = np.maximum(calm, low)[..., None]
img = img * (1 - k) + PAGE * k
Image.fromarray(img.clip(0, 255).astype("uint8")).save(Path(__file__).with_name("scene.jpg"), quality=90, subsampling=0)
