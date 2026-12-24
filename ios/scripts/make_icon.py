#!/usr/bin/env python3
"""Draws the app icon: a phone opened like a book, as the two 1024x1024 layers of ios/PhoneDuo/AppIcon.icon
(Icon Composer's format: iOS adds the glass) and a flat copy for the documents. Needs Pillow.

    python3 ios/scripts/make_icon.py
"""
import os
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
N, K = 1024, 3  # drawn three times as large, then reduced

def ramp(top, bottom):
    line = Image.new("RGB", (1, N * K))
    for y in range(N * K):
        t = y / (N * K - 1)
        line.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return line.resize((N * K, N * K))

def pane(points, radii, top, bottom):
    """A leaf of the phone: a quadrilateral with rounded corners, filled from top to bottom."""
    mask = Image.new("L", (N * K, N * K), 0)
    draw = ImageDraw.Draw(mask)
    outline = []
    for i, (x, y) in enumerate(points):
        r = radii[i]
        for (px, py), into in ((points[i - 1], True), (points[(i + 1) % 4], False)):
            d = ((px - x) ** 2 + (py - y) ** 2) ** 0.5
            q = (x + (px - x) * r / d, y + (py - y) * r / d)
            if into:
                a = q
            else:
                b = q
        for s in range(25):  # a quadratic curve round the corner
            t = s / 24
            outline.append(tuple(K * ((1 - t) ** 2 * a[j] + 2 * t * (1 - t) * (x, y)[j] + t ** 2 * b[j]) for j in (0, 1)))
    draw.polygon(outline, fill=255)
    out = ramp(top, bottom).convert("RGBA")
    out.putalpha(mask)
    return out.resize((N, N), Image.LANCZOS)

# The left leaf stands towards you, the right one lies flat.
left = pane([(196, 214), (500, 282), (500, 742), (196, 810)], [70, 16, 16, 70], (255, 255, 255), (206, 220, 255))
right = pane([(524, 282), (828, 282), (828, 742), (524, 742)], [16, 70, 70, 16], (150, 196, 255), (96, 130, 250))

assets = os.path.join(ROOT, "ios/PhoneDuo/AppIcon.icon/Assets")
left.save(os.path.join(assets, "l0.png"), optimize=True)
right.save(os.path.join(assets, "l1.png"), optimize=True)

back = ramp((20, 30, 62), (54, 22, 110)).resize((N, N)).convert("RGBA")
for leaf in (right, left):
    shade = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    shade.putalpha(leaf.getchannel("A").point(lambda a: a * 90 // 255))
    back = Image.alpha_composite(back, shade.filter(ImageFilter.GaussianBlur(26)))
    back = Image.alpha_composite(back, leaf)
round_ = Image.new("L", (N * 2, N * 2), 0)
ImageDraw.Draw(round_).rounded_rectangle((0, 0, 2 * N - 1, 2 * N - 1), 460, fill=255)
back.putalpha(round_.resize((N, N), Image.LANCZOS))
back.resize((512, 512), Image.LANCZOS).save(os.path.join(ROOT, "docs/icon.png"), optimize=True)
