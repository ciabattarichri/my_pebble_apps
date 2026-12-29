#!/usr/bin/env python3
"""Draws the app icons in Pebble style (flat colours from the Pebble 64-colour
palette, thick black outlines). Run: python3 tools/make_icons.py"""
import math
import pathlib
from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parent.parent
BLACK, WHITE = (0, 0, 0, 255), (255, 255, 255, 255)
ORANGE = (255, 85, 0, 255)        # GColorOrange
YELLOW = (255, 170, 0, 255)       # GColorChromeYellow
TAN = (170, 85, 0, 255)           # GColorWindsorTan
CLEAR = (0, 0, 0, 0)
WEDGE_FROM, WEDGE_TO = -90, 0     # elapsed time "pie", degrees (0 = 3 o'clock)


def stopwatch(d, cx, cy, r, line, crown_w, crown_h, wedge_col, face_col=WHITE):
    """Stopwatch centred in (cx, cy) with face radius r."""
    # crown (top button) + stem
    d.rectangle([cx - crown_w // 2, cy - r - line - crown_h - line * 0.8,
                 cx + crown_w // 2, cy - r - line - line * 0.8 + crown_h * 0.25], fill=BLACK)
    d.rectangle([cx - line * 0.6, cy - r - line * 1.6, cx + line * 0.6, cy - r], fill=BLACK)
    # side button (at ~45 degrees, top right)
    a = math.radians(-45)
    bx, by = cx + (r + line * 1.1) * math.cos(a), cy + (r + line * 1.1) * math.sin(a)
    d.ellipse([bx - line * 1.1, by - line * 1.1, bx + line * 1.1, by + line * 1.1], fill=BLACK)
    # body
    d.ellipse([cx - r - line, cy - r - line, cx + r + line, cy + r + line], fill=BLACK)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=face_col)
    # elapsed wedge
    d.pieslice([cx - r + line * 0.5, cy - r + line * 0.5, cx + r - line * 0.5, cy + r - line * 0.5],
               WEDGE_FROM, WEDGE_TO, fill=wedge_col)
    # hand + hub
    ha = math.radians(WEDGE_TO)
    hx, hy = cx + (r - line * 0.9) * math.cos(ha), cy + (r - line * 0.9) * math.sin(ha)
    d.line([cx, cy, hx, hy], fill=BLACK, width=max(1, int(line * 0.9)))
    d.ellipse([cx - line, cy - line, cx + line, cy + line], fill=BLACK)


def briefcase(d, x0, y0, x1, y1, line, cut_col):
    """Work briefcase badge with a cut-out margin of `cut_col` around it."""
    w, h = x1 - x0, y1 - y0
    hx0, hx1 = x0 + w * 0.32, x1 - w * 0.32          # handle
    hy0 = y0 - h * 0.30
    m = line * 1.2                                    # cut-out margin
    d.rounded_rectangle([x0 - m, hy0 - m, x1 + m, y1 + m], radius=w * 0.16 + m, fill=cut_col)
    d.rounded_rectangle([hx0, hy0, hx1, y0 + line], radius=line * 1.2, fill=BLACK)
    d.rounded_rectangle([hx0 + line, hy0 + line, hx1 - line, y0 + line], radius=line * 0.4, fill=cut_col)
    d.rounded_rectangle([x0, y0, x1, y1], radius=w * 0.12, fill=BLACK)
    d.rounded_rectangle([x0 + line, y0 + line, x1 - line, y1 - line], radius=w * 0.08, fill=TAN)
    band = y0 + h * 0.42
    d.rectangle([x0 + line, band - line * 0.5, x1 - line, band + line * 0.5], fill=BLACK)
    cx = (x0 + x1) / 2
    d.rounded_rectangle([cx - w * 0.09, band - h * 0.14, cx + w * 0.09, band + h * 0.14],
                        radius=line * 0.4, fill=BLACK)
    d.rounded_rectangle([cx - w * 0.09 + line * 0.6, band - h * 0.14 + line * 0.6,
                         cx + w * 0.09 - line * 0.6, band + h * 0.14 - line * 0.6],
                        radius=line * 0.2, fill=YELLOW)


def smooth_icon(size, background):
    """Anti-aliased icon for the app store (drawn at 8x and downscaled)."""
    S = size * 8
    img = Image.new('RGBA', (S, S), CLEAR)
    d = ImageDraw.Draw(img)
    if background:
        d.rounded_rectangle([0, 0, S - 1, S - 1], radius=S * 0.22, fill=ORANGE)
        stopwatch(d, S * 0.44, S * 0.50, S * 0.27, S * 0.05, S * 0.15, S * 0.055, YELLOW)
        briefcase(d, S * 0.50, S * 0.60, S * 0.90, S * 0.88, S * 0.04, ORANGE)
    else:
        stopwatch(d, S / 2, S * 0.56, S * 0.36, S * 0.06, S * 0.18, S * 0.07, ORANGE)
    return img.resize((size, size), Image.LANCZOS)


def pixel_menu_icon():
    """25x25 launcher icon as clean geometric pixel art (crisp on the watch):
    stopwatch + work briefcase badge."""
    size, cx, cy = 25, 10, 11
    r_out, r_in = 9.0, 7.0           # 2 px outline
    img = Image.new('RGBA', (size, size), CLEAR)
    px = img.load()
    for y in range(size):
        for x in range(size):
            dist = math.hypot(x - cx, y - cy)
            if dist <= r_in - 0.3:
                # quarter wedge from 12 to 3 o'clock = elapsed time
                px[x, y] = ORANGE if (x > cx and y < cy) else WHITE
            elif dist <= r_out - 0.3:
                px[x, y] = BLACK
    def rect(x0, y0, x1, y1, c=BLACK):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                px[x, y] = c
    rect(7, 0, 13, 1)                # crown
    rect(9, 1, 11, 2)                # stem
    rect(15, 2, 17, 4)               # side button
    rect(cx + 1, cy, cx + 6, cy)     # hand (3 o'clock)
    rect(cx - 1, cy - 1, cx + 1, cy + 1)  # hub
    # briefcase badge (bottom right), with a transparent cut-out around it
    rect(11, 13, 24, 24, CLEAR)
    rect(16, 14, 19, 14)             # handle
    rect(16, 15, 16, 15); rect(19, 15, 19, 15)
    rect(12, 16, 23, 23)             # body outline
    rect(13, 17, 22, 22, WHITE)      # white inside: the launcher shows icons in
    rect(13, 19, 22, 19)             # black & white, so keep it line-art
    rect(17, 18, 18, 20)             # clasp
    rect(17, 15, 18, 15, WHITE)      # handle hole
    return img


if __name__ == '__main__':
    pixel_menu_icon().save(ROOT / 'resources/images/menu_icon.png')
    smooth_icon(144, True).save(ROOT / 'store/icon_144.png')
    smooth_icon(48, True).save(ROOT / 'store/icon_48.png')
    smooth_icon(512, True).save(ROOT / 'store/icon_512.png')
    print('icons written')
