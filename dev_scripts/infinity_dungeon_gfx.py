#!/usr/bin/env python3
"""Generates every image in graphics/infinity_dungeon.

Run from the repository root:  python3 dev_scripts/infinity_dungeon_gfx.py
Tile and frame order must match the enums in src/infinity_dungeon.c.
"""
import math
import os
import random
import struct
from PIL import Image

OUT = "graphics/infinity_dungeon"


def hexpal(text):
    cols = [tuple(int(c[i:i + 2], 16) for i in (0, 2, 4)) for c in text.split()]
    assert len(cols) <= 16, len(cols)
    return cols + [(0, 0, 0)] * (16 - len(cols))


def save(name, w, h, px, pal):
    img = Image.new("P", (w, h))
    img.putpalette([v for c in pal for v in c])
    img.putdata([px[y][x] for y in range(h) for x in range(w)])
    img.save(f"{OUT}/{name}.png", bits=4)


def grid(w, h, v=0):
    return [[v] * w for _ in range(h)]


def blit(dst, src, ox, oy):
    for y, row in enumerate(src):
        for x, v in enumerate(row):
            dst[oy + y][ox + x] = v


def noise(rng, size, cells):
    """Tileable smooth noise in 0..1."""
    g = [[rng.random() for _ in range(cells)] for _ in range(cells)]
    out = grid(size, size)
    for y in range(size):
        for x in range(size):
            fx, fy = x * cells / size, y * cells / size
            x0, y0 = int(fx), int(fy)
            tx, ty = fx - x0, fy - y0
            tx, ty = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty)
            a, b = g[y0][x0], g[y0][(x0 + 1) % cells]
            c, d = g[(y0 + 1) % cells][x0], g[(y0 + 1) % cells][(x0 + 1) % cells]
            out[y][x] = (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty
    return out


# ---------------------------------------------------------------- dungeon tiles
# 0 clear, 1 outline, 2-6 floor ramp, 7-11 wall ramp, 12-14 accent, 15 highlight
THEMES = {
    "moon":     "000000 10101c 383c50 444a60 525870 626a82 7a829a 20202e 303244 44485e 5e647c 868ea6 2c6488 48a0c8 98e0f0 e8f0f8",
    "asteroid": "000000 180c0c 4a2c24 58362a 684232 7a503c 94684c 281414 3c2020 543028 704438 98644c a83010 e87018 f8c040 f8f0c0",
    "crystal":  "000000 140c28 342858 403268 4e3e7a 5e4c8e 7864a8 1c1238 2c1e50 40306c 5a468c 8468b4 208890 40c8c0 a0f8e8 f8f0f8",
    "station":  "000000 0c141c 3c4650 48545e 56626c 66747e 84929c 1c2832 2c3a46 40505e 5a6c7a 8c9ca8 b04018 f09020 58d0f0 f0f8f8",
    "lava":     "000000 100808 3e3634 4c4240 5a4e4c 685a58 84726c 1c1416 2c2022 40302e 5a4440 80645a b81808 f85010 f8d048 f8f8d0",
    "ice":      "000000 102038 5c88a8 6c9cbc 80b0cc 98c4dc c0e4f0 284868 386088 4c7ca4 70a4c4 a8d8ec 58a8e0 a0e0f8 e0f8f8 f8f8f8",
    "spore":    "000000 0c1810 283c28 324a30 3e5a38 4c6c40 688c50 14241c 1e3628 2c4c34 406844 64905c a03088 e060b0 f8c0d8 f8f8d8",
    "ruin":     "000000 1c1408 685838 786844 887850 9c8c60 b8a878 382c18 4c3e24 665434 847048 b09868 188078 38d0b8 b0f8e0 f8f8e8",
    "shadow":   "000000 040208 2e2844 3a3256 463c66 544878 70629a 0a0612 120c1e 1e1630 32284a 58487c 680888 b838e0 f0a0f8 f8f0f8",
    "ocean":    "000000 041420 18485c 20586c 2a6a7c 387e8c 58a0a4 0c283c 143a50 1e5066 306c80 5098a0 d04858 f88878 f8d8a8 f0f8f8",
}


def rock_floor(rng):
    n = noise(rng, 16, 4)
    t = grid(16, 16)
    for y in range(16):
        for x in range(16):
            v = n[y][x] + rng.uniform(-.12, .12)
            t[y][x] = 3 if v < .34 else 4 if v < .78 else 5
    return t


def crater(t, cx, cy, r):
    for y in range(16):
        for x in range(16):
            d = math.hypot(x - cx, (y - cy) * 1.35)
            if d < r - 1:
                t[y][x] = 2
            elif d < r + .3:
                t[y][x] = 2 if y < cy else 6
            elif d < r + 1.2 and y < cy:
                t[y][x] = 5


def rock_top(rng):
    n = noise(rng, 16, 4)
    t = grid(16, 16)
    for y in range(16):
        for x in range(16):
            v = n[y][x] + rng.uniform(-.1, .1)
            t[y][x] = 7 if v < .3 else 8 if v < .72 else 9
    return t


def rock_face(rng):
    t = grid(16, 16)
    heights = [rng.randint(0, 1) for _ in range(16)]
    for x in range(16):
        for y in range(16):
            if y < 2 + heights[x]:
                v = 11
            elif y < 5:
                v = 10
            elif y < 11:
                v = 9 if (x + y // 5) % 5 else 8
            elif y < 14:
                v = 8 if (x + y // 4) % 4 else 7
            else:
                v = 7
            t[y][x] = v
    t[15] = [1] * 16
    return t


def rim(rng):
    """Ragged rock hanging below the island into space."""
    t = grid(16, 16)
    n = noise(rng, 16, 4)
    for x in range(16):
        depth = 4 + int(n[3][x] * 11)
        for y in range(16):
            if y < depth:
                t[y][x] = 9 if y < 2 else 8 if y < depth // 2 + 1 else 7
            elif y == depth:
                t[y][x] = 1
    return t


def crystal_shape(t, cx, base, h, w):
    for y in range(max(0, base - h), base + 1):
        p = (y - (base - h)) / h
        half = w * min(1, p * 2.2)
        for x in range(16):
            d = x - cx
            if abs(d) <= half:
                t[y][x] = 14 if d < -half * .3 else 13 if d < half * .5 else 12
        for x in (int(cx - half) - 1, int(cx + half) + 1):
            if 0 <= x < 16:
                t[y][x] = 1


def panel(light, a, b, c):
    t = grid(16, 16, a)
    for i in range(16):
        t[0][i] = t[i][0] = b
        t[15][i] = t[i][15] = c
    for x, y in ((2, 2), (13, 2), (2, 13), (13, 13)):
        t[y][x] = light
    return t


def station_tiles():
    f1, f2, f4 = (panel(6, 4, 5, 2) for _ in range(3))
    f3 = panel(6, 3, 4, 2)
    for i in range(4, 12):
        f2[7][i] = 3
        f2[8][i] = 5
        for y in range(4, 12, 2):
            f3[y][i] = 2
    for y in range(6, 10):
        for x in range(3, 13):
            f4[y][x] = 13 if (x + y) % 6 < 3 else 1
    top, top2 = panel(10, 8, 9, 7), panel(10, 8, 9, 7)
    for i in range(3, 13):
        top2[7][i] = 7
        top2[8][i] = 9
    face = grid(16, 16, 9)
    for x in range(16):
        face[0][x] = 11
        face[1][x] = 10
        face[12][x] = 8
        face[13][x] = face[14][x] = 7
        face[15][x] = 1
    for y in range(2, 13):
        face[y][0] = face[y][15] = 8
    window = [r[:] for r in face]
    for y in range(4, 9):
        for x in range(4, 12):
            window[y][x] = 1 if y in (4, 8) or x in (4, 11) else 14
    window[5][5] = window[5][6] = 15
    low = grid(16, 16)
    for x in range(16):
        for y in range(9):
            low[y][x] = 9 if y < 2 else 8 if y < 6 else 7
        low[9][x] = 1
        if 5 <= x <= 10:
            for y in range(9, 13):
                low[y][x] = 13 if y < 11 else 12
    return [f1, f2, f3, f4, top, face, top2, low, window]


def spots(t, places, color, light):
    """Small round things with a lighter upper left side."""
    for cx, cy, r in places:
        for y in range(16):
            for x in range(16):
                if math.hypot(x - cx, y - cy) <= r:
                    t[y][x] = light if x + y < cx + cy else color


def mushroom(t, cx, base, w):
    for y in range(base - 2, base + 1):
        t[y][cx] = t[y][cx + 1] = 15
    for i, half in enumerate((w - 2, w - 1, w)):
        for x in range(cx - half + 1, cx + half + 1):
            t[base - 5 + i][x] = 14 if (x + i) % 4 == 0 else 13 if i < 2 else 12


def crack(t, rng, colors):
    x = 3
    for y in range(1, 15):
        for i, c in enumerate(colors):
            t[y][x + i] = c
        x = max(1, min(13, x + rng.choice((0, 1, 1, 2, -1))))


def ruin_tiles(rng):
    """Old stone slabs, walls of bricks and signs that still glow."""
    f1, f2, f3, f4 = (panel(4, 4, 5, 3) for _ in range(4))
    for t in (f1, f2, f3, f4):
        for _ in range(9):
            t[rng.randrange(1, 15)][rng.randrange(1, 15)] = rng.choice((3, 5))
    for i in range(16):
        f2[7][i], f2[8][i] = 3, 5
    crack(f3, rng, (2, 3))
    for y in range(4, 12):
        for x in range(4, 12):
            if max(abs(x - 7.5), abs(y - 7.5)) > 3 or 7 <= x <= 8 and 7 <= y <= 8:
                f4[y][x] = 12
    top, top2 = panel(10, 8, 9, 7), panel(10, 8, 9, 7)
    crack(top2, rng, (7,))
    face = grid(16, 16, 9)
    for y in range(16):
        for x in range(16):
            row = y // 4
            if y % 4 == 3 or (x + row % 2 * 4) % 8 == 7:
                face[y][x] = 8 if y < 11 else 7
            elif y % 4 == 0:
                face[y][x] = 10
    face[0] = [11] * 16
    face[15] = [1] * 16
    deco = [r[:] for r in face]
    for y, row in enumerate(("..XXXX..", ".X....X.", "X..XX..X", "X..XX..X", ".X....X.", "..XXXX..", "...XX...", "..XXXX..")):
        for x, c in enumerate(row):
            if c == "X":
                deco[4 + y][4 + x] = 14 if y < 3 else 13
    return [f1, f2, f3, f4, top, face, top2, rim(rng), deco]


def cave_tiles(name, rng):
    f1, f2, f3, f4 = (rock_floor(rng) for _ in range(4))
    top, top2 = rock_top(rng), rock_top(rng)
    face, deco, low = rock_face(rng), rock_face(rng), rim(rng)
    if name == "moon":
        crater(f3, 5, 6, 3)
        crater(f4, 8, 8, 6)
        crater(top2, 8, 8, 4)
        top2 = [[{2: 7, 6: 10, 5: 9}.get(v, v) for v in row] for row in top2]
        crystal_shape(deco, 8, 13, 8, 2)
    elif name == "asteroid":
        x = 2
        for y in range(1, 15):
            f4[y][x] = 14 if rng.random() < .35 else 13
            f4[y][x + 1] = 12
            x = max(1, min(13, x + rng.choice((0, 1, 1, 2, -1))))
        crater(f3, 9, 9, 4)
        for y in range(4, 14):
            for i, c in enumerate((14, 13, 12)):
                deco[y][6 + (y // 3) % 2 + i] = c
    elif name == "lava":
        crack(f3, rng, (12,))
        crack(f4, rng, (12, 13))
        for y in range(16):
            for x in range(16):
                d = math.hypot(x - 9, (y - 9) * 1.3)
                if d < 5:
                    f4[y][x] = 14 if d < 2 else 13 if d < 3.6 else 12
                    top2[y][x] = 14 if d < 1.5 else 13 if d < 2.8 else 12 if d < 4 else 7
        for y in range(2, 15):
            for i, c in enumerate((12, 13, 14, 13, 12)):
                deco[y][5 + i + (y // 5) % 2] = c
    elif name == "ice":
        for i in range(5):
            f3[4 + i][9 - i] = f3[5 + i][12 - i] = 15 if i in (1, 2) else 6
        crystal_shape(f4, 7, 12, 7, 2)
        for i in range(6):
            top2[5 + i][10 - i] = top2[6 + i][12 - i] = 11
        for x, length in ((1, 6), (4, 10), (7, 7), (10, 12), (13, 8)):
            for y in range(1, length):
                deco[y][x] = 15 if y < 3 else 14
                if y < length * .6:
                    deco[y][x + 1] = 13
    elif name == "spore":
        for x, y in ((3, 5), (11, 4), (6, 12), (13, 11)):
            f3[y][x] = f3[y - 1][x + 1] = f3[y - 1][x - 1] = 6
        mushroom(f4, 5, 13, 4)
        mushroom(f4, 11, 9, 3)
        spots(top2, ((4, 5, 1.6), (11, 10, 2.2)), 12, 13)
        mushroom(deco, 4, 13, 4)
        mushroom(deco, 11, 12, 3)
    elif name == "shadow":
        crack(f3, rng, (2,))
        crack(f4, rng, (12, 13))
        spots(top2, ((8, 8, 1.2),), 12, 13)
        for cx in (4, 10):  # Eyes in the dark
            for x, y, c in ((0, 0, 12), (1, 0, 13), (2, 0, 12), (0, 1, 13), (1, 1, 15), (2, 1, 13), (1, 2, 12)):
                deco[6 + y][cx + x] = c
    elif name == "ocean":
        for y in range(3, 15, 4):
            for x in range(16):
                f3[y + (x // 4) % 2][x] = 5
        spots(f4, ((4, 11, 1.5), (11, 5, 2)), 13, 14)
        f4[12][12] = f4[3][4] = 15
        spots(top2, ((5, 6, 1.5), (11, 10, 1)), 12, 13)
        for x, h in ((3, 7), (5, 10), (7, 6), (11, 9), (13, 6)):  # Coral
            for y in range(14 - h, 14):
                deco[y][x] = 14 if y < 15 - h else 13 if x % 4 == 1 else 12
        for x in range(3, 8):
            deco[11][x] = 12
        for x in range(11, 14):
            deco[12][x] = 12
    else:
        crystal_shape(f4, 6, 12, 8, 2)
        crystal_shape(f4, 11, 13, 5, 1.4)
        for x, y in ((4, 5), (12, 10), (9, 3)):
            f3[y][x] = 13
        crystal_shape(deco, 5, 13, 10, 2)
        crystal_shape(deco, 11, 13, 7, 2)
        crystal_shape(top2, 8, 12, 8, 2.4)
    return [f1, f2, f3, f4, top, face, top2, low, deco]


def entrance(face):
    """The way into a cave, seen from space: a dark arch with a glowing frame."""
    t = [r[:] for r in face]
    for y in range(1, 16):
        for x in range(16):
            d = abs(x - 7.5) if y > 7 else math.hypot(x - 7.5, y - 7.5)
            if d < 5:
                t[y][x] = 1
            elif d < 6:
                t[y][x] = 14
            elif d < 7:
                t[y][x] = 13
    return t


def make_theme(name):
    rng = random.Random(name)
    order = [grid(16, 16)] + (station_tiles() if name == "station" else ruin_tiles(rng) if name == "ruin" else cave_tiles(name, rng))
    order.append(entrance(order[6]))
    # 16 px wide sheet: each metatile's four 8x8 tiles come out as TL TR BL BR
    sheet = grid(16, 16 * len(order))
    for i, t in enumerate(order):
        blit(sheet, t, 0, 16 * i)
    save(f"tiles_{name}", 16, len(sheet), sheet, hexpal(THEMES[name]))


# ------------------------------------------------------------------ space sky
SPACE = {
    "moon":     "040410 040410 080a1c 0c1028 101838 182448 20305c 404868 8890b0 f8f8f8",
    "asteroid": "080408 080408 140810 200c14 301018 401820 542428 685048 b09080 f8f0e0",
    "crystal":  "060414 060414 0c0824 140c38 20104c 301860 402478 504880 a090c8 f8f0f8",
    "station":  "020810 020810 04101c 08182c 0c2440 103454 184868 406070 88a8b8 f8f8f8",
    "lava":     "080202 080202 180606 280a08 3c100a 54180c 782810 886048 c0a080 f8f0e0",
    "ice":      "040814 040814 081428 0c203c 143054 1c4470 306898 6090b0 a8d0e0 f8f8f8",
    "spore":    "040a08 040a08 081810 0c2418 143420 204828 386838 588060 98b898 f8f8f0",
    "ruin":     "0a0804 0a0804 181408 24200e 342e14 48401c 686028 807850 b0a888 f8f8f0",
    "shadow":   "020004 020004 08040e 0e0818 160c26 201236 341c54 503c70 8870a8 f0e8f8",
    "ocean":    "000810 000810 04141c 06222c 0a3440 0e4854 187078 408890 88b8c0 f0f8f8",
}


def make_space():
    rng = random.Random("space")
    n1, n2 = noise(rng, 128, 3), noise(rng, 128, 8)
    bayer = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
    px = grid(128, 128)
    for y in range(128):
        for x in range(128):
            v = max(0, n1[y][x] * .75 + n2[y][x] * .35 - .34) * 8
            px[y][x] = 1 + min(5, int(v + bayer[y % 4][x % 4] / 16))
    for _ in range(70):
        px[rng.randrange(128)][rng.randrange(128)] = rng.choice((7, 8, 8, 9))
    for _ in range(7):
        x, y = rng.randrange(2, 126), rng.randrange(2, 126)
        px[y][x] = 9
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            px[y + dy][x + dx] = 8
    for name, pal in SPACE.items():
        save(f"space_{name}", 128, 128, px, hexpal(pal))


# ------------------------------------------------------------------ projectiles
TYPES = [  # dark, mid, light, shape; indexed by type id (9 is the unused ??? type)
    ("a09080", "d0c8b8", "f8f8f0", "star"), ("a03020", "e06040", "f8c8a0", "fist"),
    ("6078c0", "98b0f0", "e8f0f8", "wing"), ("702880", "b050c0", "f0a8f0", "drop"),
    ("906020", "d0a048", "f8e0a0", "rock"), ("705020", "a88848", "e0c890", "rock"),
    ("587010", "98b820", "e0f078", "star"), ("382860", "6850a0", "b8a0f0", "orb"),
    ("587080", "98b0c0", "f0f8f8", "star"), ("408060", "60a080", "a0e0c0", "orb"),
    ("c02808", "f07018", "f8e050", "flame"), ("1850b0", "4090f0", "c0e8f8", "drop"),
    ("187028", "48b040", "b8f088", "leaf"), ("b07800", "f0c010", "f8f8a8", "bolt"),
    ("b02868", "f060a0", "f8c0e0", "ring"), ("3890b0", "80d8e8", "f0f8f8", "crystal"),
    ("4018a0", "7848f0", "c0b0f8", "flame"), ("181820", "504058", "a088a0", "wing"),
    ("b04890", "f080c0", "fff0f8", "star"),
]
BOLT = ["......3333......", ".....33332......", ".....3332.......", "....33332.......", "....3332........", "...33322222.....",
        "...33333332.....", "....1113332.....", "......3332......", ".....3332.......", ".....332........", "....332.........",
        "....32..........", "...32...........", "...2............", "................"]


def shape(kind, x, y):
    """Returns 0 (clear) or 1..3 (dark..light) for a pixel of a 16x16 projectile."""
    dx, dy = x - 7.5, y - 7.5
    r = math.hypot(dx, dy)
    lit = math.hypot(dx + 1.5, dy + 1.5)
    if kind == "orb":
        return 0 if r > 5.6 else 1 if r > 4.4 else 3 if lit < 2 else 2
    if kind == "ring":
        return 0 if r > 6.6 or r < 2 else 1 if r > 5.6 else 3 if 3.4 < r < 4.6 else 2
    if kind == "star":
        a = abs(dx) ** .6 + abs(dy) ** .6
        return 0 if a > 3.3 else 1 if a > 2.8 else 2 if a > 2 else 3
    if kind == "crystal":
        a = abs(dx) * 1.5 + abs(dy)
        return 0 if a > 7 else 1 if a > 5.6 else 3 if dx < 0 else 2
    if kind == "rock":
        a = max(abs(dx), abs(dy), (abs(dx) + abs(dy)) * .72)
        return 0 if a > 5.6 else 1 if a > 4.6 or (dx > 1 and dy > 1) else 3 if lit < 2.4 else 2
    if kind in ("flame", "drop"):
        w = 5 if dy > 1 else 5 * (dy + 7.5) / 8.5
        rr = math.hypot(dx, dy - 1.5) if dy > 1 else abs(dx)
        if abs(dx) > w or rr > 5.4:
            return 0
        if abs(dx) > w - 1.3 or rr > 4.2:
            return 1
        if kind == "flame":
            return 3 if abs(dx) < 1.8 and dy > 0 else 2
        return 3 if dx < -1 and dy > 0 else 2
    if kind == "leaf":
        u, v = (dx + dy) * .7, (dx - dy) * .7
        a = abs(u) / 7 + (abs(v) / 4) ** 1.4
        return 0 if a > 1 else 1 if a > .72 else 3 if abs(v) < .8 else 2
    if kind == "bolt":
        return int(BOLT[y][x].replace(".", "0"))
    if kind == "wing":
        return 0 if r > 6.8 or math.hypot(dx + 3.4, dy) < 5.4 else 1 if r > 5.8 else 3 if r < 4 else 2
    if kind == "fist":
        if max(abs(dx) * .95, abs(dy) * 1.1) > 5.4:
            return 0
        return 1 if max(abs(dx) * .95, abs(dy) * 1.1) > 4.4 or (dy < 0 and x in (5, 8, 11)) else 3 if dy < -2 else 2
    raise ValueError(kind)


def make_projectiles():
    # Five types share one palette (three colours each), so four palettes cover all.
    sheet = grid(16, 16 * len(TYPES))
    pals = [[(0, 0, 0)] for _ in range(4)]
    for t, (a, b, c, kind) in enumerate(TYPES):
        pals[t // 5] += hexpal(f"{a} {b} {c}")[:3]
        for y in range(16):
            for x in range(16):
                v = shape(kind, x, y)
                sheet[16 * t + y][x] = t % 5 * 3 + v if v else 0
    pals = [p + [(0, 0, 0)] * (16 - len(p)) for p in pals]
    save("projectiles", 16, len(sheet), sheet, pals[0])
    for i, p in enumerate(pals):
        write_pal(f"projectiles_{i}", p)


# ------------------------------------------------------------------ interface
UI = hexpal("000000 101018 f8f8f8 48d060 f0c830 e84038 383848 98a0b0 58c8f8 2878c8 f88098 b02848 60b840 f8e878 c08020 ffffff")
DIGITS = ["111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
          "111100111001111", "111100111101111", "111001010010010", "111101111101111", "111101111001111"]

# Burned, slowed down, paralyzed, poisoned, in the team, shiny (three tiers),
# crystal. The digits are colors of UI.
STATUS_ICONS = [
    "...1.... ..151... ..1551.. .155151. .1545551 .1544551 ..14441. ...111..",
    "...11... .118811. .182281. 18222281 18222281 .182281. .118811. ...11...",
    "...1111. ..1441.. .1441... .144441. ..11441. ..1441.. .1411... .111....",
    "..1111.. .1bbbb1. 1b2bb2b1 1b2bb2b1 1bbbbbb1 .1b22b1. .1bbbb1. ..1111..",
    "...11... ..1dd1.. 111dd111 14dddd41 .14dd41. .144441. 1441.441 .11...1.",
    "...22... ...22... ..2dd2.. 22dddd22 22dddd22 ..2dd2.. ...22... ...22...",
    "...88... ...88... ..8998.. 88999988 88999988 ..8998.. ...88... ...88...",
    "...55... ...55... ..5445.. 55444455 55444455 ..5445.. ...55... ...55...",
    "...11... ..1221.. .128821. 12288881 18288891 .188891. ..1891.. ...11...",
]


def make_ui():
    bars = grid(16, 8 * 16)  # the last one is the second bar of strong Pokémon
    for n in range(16):
        col = 8 if n == 15 else 3 if n > 7 else 4 if n > 3 else 5
        for y in range(2, 6):
            for x in range(16):
                edge = y in (2, 5) or x in (0, 15)
                bars[8 * n + y][x] = 1 if edge else col if x <= n else 6
    save("hp_bars", 16, 128, bars, UI)

    digits = grid(8, 8 * 40)  # white, yellow, red, green
    for c, col in enumerate((2, 4, 5, 3)):
        for d, bits in enumerate(DIGITS):
            oy = 8 * (c * 10 + d)
            cells = [(x, y) for y in range(5) for x in range(3) if bits[y * 3 + x] == "1"]
            for x, y in cells:
                for ox in range(3):
                    for py in range(3):
                        digits[oy + y + py][x + ox + 1] = 1
            for x, y in cells:
                digits[oy + y + 1][x + 2] = col
    save("digits", 8, 320, digits, UI)

    status = grid(8, 8 * len(STATUS_ICONS))
    for n, rows in enumerate(STATUS_ICONS):
        for y, row in enumerate(rows.split()):
            for x, c in enumerate(row):
                status[8 * n + y][x] = 0 if c == "." else int(c, 16)
    save("status", 8, len(status), status, UI)

    berry = grid(16, 16)
    marker = grid(16, 16)
    ball = grid(16, 16)
    for y in range(16):
        for x in range(16):
            r = math.hypot(x - 7.5, y - 9)
            if r < 5.6:
                berry[y][x] = 1 if r > 4.6 else 10 if math.hypot(x - 6, y - 7.5) < 1.8 else 5 if r < 3.6 else 11
            if 2 <= y <= 4 and abs(x - 7.5) < 4.5 - abs(y - 3):
                berry[y][x] = 12 if y < 4 else 1
            r = math.hypot(x - 7.5, y - 7.5)
            if r < 6.6:
                ball[y][x] = 1 if r > 5.6 or y in (7, 8) else 11 if y < 7 and x > 10 else 5 if y < 7 else 7 if x > 10 else 2
                if math.hypot(x - 5.5, y - 4.5) < 1:
                    ball[y][x] = 10
            if r < 2.6:
                ball[y][x] = 1 if r > 1.6 else 2
            a = abs(x - 7.5) + abs(y - 7.5)
            marker[y][x] = 0 if a > 7 else 1 if a > 5.6 else 4 if a > 3 else 13
    save("berry", 16, 16, berry, UI)
    save("ball", 16, 16, ball, UI)
    save("marker", 16, 16, marker, UI)

    cursor = grid(32, 32)
    for y in range(32):
        for x in range(32):
            e = min(x, y, 31 - x, 31 - y)
            if min(x, 31 - x) < 10 and min(y, 31 - y) < 10 and e < 3:
                cursor[y][x] = 4 if e == 1 else 1
    save("cursor", 32, 32, cursor, UI)

    orb = grid(8, 8)
    for y in range(8):
        for x in range(8):
            a = math.hypot(x - 3.5, y - 3.5)
            orb[y][x] = 0 if a > 3.9 else 9 if a > 2.8 else 2 if math.hypot(x - 2.5, y - 2.5) < 1 else 8
    save("exp_orb", 8, 8, orb, UI)

    chest = grid(32, 64)  # closed, open
    for f in range(2):
        for y in range(10, 28):
            for x in range(5, 27):
                v = 1 if x in (5, 26) or y in (10, 17, 27) else 4 if x in (8, 23) or y in (11, 18, 26) else 9
                if f and y < 17 and v != 1:  # starry inside
                    v = 8 if (x * 5 + y * 3) % 7 == 0 else 2 if (x * 3 + y * 7) % 11 == 0 else 6
                chest[32 * f + y][x] = v
        if not f:
            for y in range(15, 21):
                for x in range(14, 18):
                    chest[y][x] = 1 if y in (15, 20) or x in (14, 17) else 13
        for x, y in ((12, 23), (20, 22), (16, 24)):  # stars on the front
            chest[32 * f + y][x] = 2
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                chest[32 * f + y + dy][x + dx] = 8
    save("chest", 32, 64, chest, UI)

    cage = grid(32, 32)
    for y in range(3, 31):
        for x in range(3, 29):
            if y in (3, 30) or x in (3, 28):
                cage[y][x] = 1
            elif y in (4, 5, 28, 29):
                cage[y][x] = 8 if y in (4, 28) else 9
            elif x % 6 in (3, 4):
                cage[y][x] = 8 if x % 6 == 3 else 9
    save("cage", 32, 32, cage, UI)

    pal = hexpal("000000 101020 303850 505c78 8090a8 102060 1848a8 3088e8 70d0f8 e0f8f8 401878 7838c0 b880f0 f8f8f8")
    portal = grid(32, 32 * 3)  # closed, open 1, open 2
    for f in range(3):
        for y in range(32):
            for x in range(32):
                dx, dy = x - 15.5, (y - 15.5) * 1.15
                r = math.hypot(dx, dy)
                if r >= 15.4:
                    continue
                v = 1 if r > 14.4 else 4 if r > 13 and dy < 0 else 3 if r > 12 else 2 if r > 11 else 1
                if r <= 11 and f:
                    s = (math.atan2(dy, dx) / math.tau * 3 + r / 7 + (f - 1) * .5) % 1
                    v = 9 if r < 2.5 else 8 if s < .25 else 7 if s < .5 else 12 if s < .7 else 6
                portal[32 * f + y][x] = v
    save("portal", 32, 96, portal, pal)


# ---------------------------------------------------------------- HUD windows
# The first ten colors match the COL_ enum in src/infinity_dungeon.c
HUD = hexpal("000000 0c0c24 f8f8f8 080818 48d868 f8c830 f04840 48a0f8 9098c0 20203c 181440 2c1a60 482880 50d0f8 d868c8 a8b8f0")


def nebula_panel(name, w, h, seed, frame, border_y=None):
    """Dark nebula with stars. frame: closed glowing border, else one glowing line at border_y."""
    rng = random.Random(seed)
    n1, n2 = noise(rng, 256, 5), noise(rng, 256, 16)
    bayer = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
    px = grid(w, h)
    for y in range(h):
        for x in range(w):
            v = max(0, n1[y * 2][x] * .8 + n2[y * 2][x] * .3 - .38) * 6.5
            px[y][x] = (1, 10, 11, 12)[min(3, int(v + bayer[y % 4][x % 4] / 16))]
    for _ in range(w * h // 150):
        px[rng.randrange(h)][rng.randrange(w)] = rng.choice((8, 15, 15, 12))
    if frame:
        for y in range(h):
            for x in range(w):
                e = min(x, y, w - 1 - x, h - 1 - y)
                corner = min(x, w - 1 - x) + min(y, h - 1 - y)
                if corner < 2:
                    px[y][x] = 0
                elif e == 0 or corner == 2:
                    px[y][x] = 13 if corner > 14 else 15
                elif e == 1:
                    px[y][x] = 12
    elif border_y is not None:
        for x in range(w):
            px[border_y][x] = 13 if abs(x - w / 2) > w / 4 else 15 if abs(x - w / 2) < w / 12 else 7
    save(name, w, h, px, HUD)


def make_hud():
    nebula_panel("hud_top", 240, 16, "top", False)
    nebula_panel("hud_bottom", 240, 16, "bottom", False, 0)
    nebula_panel("hud_banner", 176, 32, "banner", True)
    nebula_panel("hud_menu", 208, 80, "menu", True)
    nebula_panel("hud_item", 176, 24, "item", True)
    nebula_panel("hud_options", 208, 96, "options", True)
    nebula_panel("hud_goal", 72, 16, "goal", True)
    nebula_panel("hud_pause", 208, 120, "pause", True)
    nebula_panel("hud_info", 240, 40, "info", False, 0)
    buttons = grid(16, 32)  # round A and B buttons
    for b, glyph in enumerate((".##. #..# #### #..# #..#".split(), "###. #..# ###. #..# ###.".split())):
        for y in range(16):
            for x in range(16):
                d = math.hypot(x - 5.5, y - 6.5)
                if d < 5.9:
                    buttons[16 * b + y][x] = 15 if d > 4.9 else (6, 7)[b]
        for y, row in enumerate(glyph):
            for x, c in enumerate(row):
                if c == "#":
                    buttons[16 * b + y + 4][x + 4] = 2
    save("hud_buttons", 16, 32, buttons, HUD)


# ---------------------------------------------------------------- auras of strong enemies
AURA_PALS = [
    hexpal("000000 581870 9030b0 d858c8 f8a0d8 f8f0f8" + " 000000" * 10),  # mega
    hexpal("000000 702808 b85010 f08820 f8c840 f8f8c8" + " 000000" * 10),  # totem
    hexpal("000000 104878 1880b0 30c0d8 90f0e8 f8f8f8" + " 000000" * 10),  # legendary
]


def make_auras():
    """Flames around the Pokémon, dithered so that the ground shows through. Two frames."""
    bayer = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
    px = grid(64, 128)
    for f in range(2):
        for y in range(64):
            for x in range(64):
                dx, dy = x - 31.5, y - 35.5
                a, d = math.atan2(dy, dx), math.hypot(dx, dy * .95)
                up = max(0, -dy / (d + 1))
                tip = 21 + up * 5 + 4.5 * math.sin(a * 9 + f * 3.14) * (.5 + up)
                if d > tip:
                    continue
                v = (d - 8) / (tip - 8)  # 1 at the edge of the flames, 0 near the middle
                if v < .1 or v * 1.15 < bayer[y % 4][x % 4] / 16:
                    continue
                px[64 * f + y][x] = 5 if v > .95 and up > .6 else 4 if v > .86 else 3 if v > .68 else 2 if v > .42 else 1
    save("aura", 64, 128, px, AURA_PALS[0])
    for i, p in enumerate(AURA_PALS):
        write_pal(f"aura_{i}", p)


# ---------------------------------------------------------------- intro and title
LETTERS = {
    "D": "####. #...# #...# #...# #...# #...# ####.", "E": "##### #.... #.... ####. #.... #.... #####",
    "F": "##### #.... #.... ####. #.... #.... #....", "G": ".#### #.... #.... #..## #...# #...# .####",
    "I": "### .#. .#. .#. .#. .#. ###", "K": "#...# #..#. #.#.. ##... #.#.. #..#. #...#",
    "M": "#...# ##.## #.#.# #.#.# #...# #...# #...#", "N": "#...# ##..# ##..# #.#.# #..## #..## #...#",
    "O": ".###. #...# #...# #...# #...# #...# .###.", "P": "####. #...# #...# ####. #.... #.... #....",
    "T": "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#..", "U": "#...# #...# #...# #...# #...# #...# .###.",
    "Y": "#...# #...# .#.#. ..#.. ..#.. ..#.. ..#..",
}


def scale2x(m):
    """Doubles the size and rounds the corners."""
    h, w = len(m), len(m[0])
    at = lambda x, y: m[y][x] if 0 <= x < w and 0 <= y < h else 0
    out = grid(w * 2, h * 2)
    for y in range(h):
        for x in range(w):
            p, a, b, c, d = at(x, y), at(x, y - 1), at(x + 1, y), at(x - 1, y), at(x, y + 1)
            out[2 * y][2 * x] = a if c == a and c != d and a != b else p
            out[2 * y][2 * x + 1] = b if a == b and a != c and b != d else p
            out[2 * y + 1][2 * x] = c if d == c and d != b and c != a else p
            out[2 * y + 1][2 * x + 1] = d if b == d and b != a and d != c else p
    return out


def draw_word(px, word, top, doublings, colors):
    rows = [".".join(LETTERS[c].split()[y] for c in word) for y in range(7)]
    m = [[0] * (len(rows[0]) + 2)] + [[0] + [int(c == "#") for c in row] + [0] for row in rows] + [[0] * (len(rows[0]) + 2)]
    for _ in range(doublings):
        m = scale2x(m)
    h, w = len(m), len(m[0])
    left = (240 - w) // 2
    at = lambda x, y: 0 <= x < w and 0 <= y < h and m[y][x]
    for y in range(-3, h + 5):
        for x in range(-3, w + 4):
            if not (0 <= top + y < len(px) and 0 <= left + x < 240):
                continue
            if at(x, y):
                light = not at(x, y - 1) or not at(x - 1, y)
                c = 2 if light else colors[min(len(colors) - 1, y * len(colors) // h)]
            elif any(at(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)) or at(x, y - 2) or at(x, y - 3):
                c = 1  # outline and shadow below
            elif any(at(x + i, y + j) for i in (-2, 0, 2) for j in (-2, 0, 2)):
                c = 3  # glow
            else:
                continue
            px[top + y][left + x] = c


def make_title():
    pal = hexpal("000000 080818 f8f8f8 503090 f8f0a0 f8d040 f0a020 d87018 a0f0f8 58c8f8 3088e8 3858c8 e8e0f8 c0a8f0 9870d8 000000")
    px = grid(240, 80)
    draw_word(px, "POKEMON", 2, 1, (12, 12, 13, 13, 14))
    for i in range(3):  # accent of the E
        px[2 - i + 1][113 + i] = px[2 - i + 1][114 + i] = 2
    draw_word(px, "INFINITY", 18, 2, (4, 4, 5, 5, 6, 6, 7))
    draw_word(px, "DUNGEON", 52, 1, (8, 8, 9, 9, 10, 11))
    for y in (61, 62):  # lines next to the last word
        for x in range(14, 72):
            for side in (x, 239 - x):
                px[y][side] = (3, 14, 13, 12)[min(3, (x - 14) // 15)] if y == 61 else 1
    for y in range(8):  # The first tile is used for the empty part of the map
        assert not any(px[y][:8])
    save("logo", 240, 80, px, pal)

    pal = hexpal("000000 100810 301810 482818 683820 885030 a87040 c89860 e8c890 f8f0d0 801808 c83010 f07018 f8b838 f8f090 000000")
    rng = random.Random("meteorite")
    n1, n2 = noise(rng, 64, 5), noise(rng, 64, 11)
    rock = grid(64, 64)
    craters = [(22, 24, 7), (39, 20, 5), (36, 38, 8), (20, 41, 5), (46, 33, 3), (28, 12, 3), (30, 52, 3)]
    for y in range(64):
        for x in range(64):
            dx, dy = x - 31.5, y - 31.5
            a = math.atan2(dy, dx)
            edge = 25 + 2.2 * math.sin(a * 3 + 1) + 1.5 * math.sin(a * 5) + 1.2 * math.sin(a * 9 + 2)
            d = math.hypot(dx, dy)
            if d > edge:
                continue
            z = math.sqrt(max(0, 1 - (d / edge) ** 2))
            light = (-dx * .55 - dy * .6) / edge + z * .65 + (n1[y][x] - .5) * .5 + (n2[y][x] - .5) * .4
            for cx, cy, cr in craters:
                q = math.hypot(x - cx, (y - cy) * 1.1) / cr
                if q < .75:
                    light -= .42 - (x - cx + y - cy) / cr * .25
                elif q < 1.05:
                    light += .16 if x - cx + y - cy > 0 else -.12
            v = 2 + max(0, min(7, int(light * 6.2 + (x + y) % 2 * .5)))
            vein = abs(n1[(y * 2) % 64][(x + 20) % 64] - .5)
            if vein < .028 and d < edge - 3:
                v = 13 if vein < .008 else 12 if vein < .017 else 11
            rock[y][x] = 1 if d > edge - 1.1 else v
    save("meteorite", 64, 64, rock, pal)

    star = grid(32, 16)  # Uses the palette of the cage
    for x in range(30):
        y = 13 - x * 12 // 30
        star[y][x] = 2 if x < 4 else 8 if x < 14 else 9 if x < 24 else 6
        if x < 10:
            star[y + 1][x] = 8
    star[12][1] = star[14][1] = 2
    save("shooting_star", 32, 16, star, UI)


# ---------------------------------------------------------------- deep space
SKY = "040414 040414 08081e 0e0c2c 16103a 201448 2c1a58"
DEEP_PALS = [
    hexpal(SKY + " 402070 60308c 8844a4 b060b8 d888c8 f0b0d0 f8d8d8 f8f4e8 a8c0f8"),  # galaxy
    hexpal(SKY + " 3c1c18 683020 904c28 b87038 d89850 f0c078 786048 b8a070 e8d8a8"),  # ringed planet
    hexpal(SKY + " 081c48 103878 1858a8 2c80c8 58b0e0 a0e0f0 287048 58a858 f0f8f8"),  # blue planet
]


def make_deep_space():
    """256x256 picture, saved as unique tiles plus a tilemap that also picks the palette."""
    size = 256
    rng = random.Random("deep")
    n1, n2, n3 = noise(rng, size, 4), noise(rng, size, 12), noise(rng, size, 28)
    bayer = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
    px, pal = grid(size, size), grid(32, 32)
    for y in range(size):
        for x in range(size):
            dither = bayer[y % 4][x % 4] / 16
            v = max(0, n1[y][x] * .8 + n2[y][x] * .35 - .52) * 9
            c = 1 + min(5, int(v + dither))
            # Spiral galaxy, tilted
            dx, dy = x - 92, y - 104
            u, w = dx * .94 + dy * .34, (dy * .94 - dx * .34) * 2
            d = math.hypot(u, w)
            if d < 84:
                swirl = math.cos(2 * (math.atan2(w, u) - math.log(d + 4) * 2.6))
                glow = 8.5 * math.exp(-d / 11) + (5.2 * max(0, swirl) ** 1.4 + .9) * math.exp(-d / 40) * (.55 + .8 * n3[y][x])
                glow *= min(1, (84 - d) / 22)
                g = int(glow + dither)
                if g >= 1:
                    c = 6 + min(8, g)
            px[y][x] = c
    for _ in range(230):
        x, y = rng.randrange(size), rng.randrange(size)
        if px[y][x] < 7:
            px[y][x] = rng.choice((6, 6, 9, 15, 15, 14))
    for _ in range(16):
        x, y = rng.randrange(2, 254), rng.randrange(2, 254)
        if px[y][x] < 7:
            px[y][x] = 14
            for ox, oy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                px[y + oy][x + ox] = 15

    def planet(cx, cy, radius, index, ring):
        reach = int(radius * (2 if ring else 1.2)) + 2
        for ty in range((cy - reach) // 8, (cy + reach) // 8 + 1):
            for tx in range((cx - reach) // 8, (cx + reach) // 8 + 1):
                inside = False
                for y in range(ty * 8, ty * 8 + 8):
                    for x in range(tx * 8, tx * 8 + 8):
                        dx, dy = x - cx, y - cy
                        d = math.hypot(dx, dy)
                        dither = bayer[y % 4][x % 4] / 16
                        rx, ry = dx * .95 + dy * .3, (dy * .95 - dx * .3) * 3.6
                        rd = math.hypot(rx, ry) / radius
                        c = None
                        if ring and 1.32 < rd < 1.9 and not 1.55 < rd < 1.62 and (ry > 0 or d > radius):
                            c = 15 if rd < 1.45 else 14 if rd < 1.75 else 13
                        elif d <= radius:
                            z = math.sqrt(max(0, 1 - (d / radius) ** 2))
                            light = max(0, (-dx * .6 - dy * .55) / radius + z * .6)
                            if ring:
                                band = math.sin((dy * .95 - dx * .3) / radius * 7) * .8
                                c = 7 + max(0, min(5, int(light * 4.6 + band + dither)))
                            else:
                                land = n2[(y * 2) % size][(x * 2) % size] > .56
                                if light < .3:
                                    c = 7 + int(light * 4 + dither)
                                elif land:
                                    c = 14 if light > .75 else 13
                                elif n3[y][(x * 2) % size] > .72:
                                    c = 15
                                else:
                                    c = 7 + max(0, min(5, int(light * 5 + dither)))
                        if c is not None:
                            px[y][x] = c
                            inside = True
                        elif px[y][x] >= 7:
                            px[y][x] = 6  # stars and glow use colors this palette does not have
                if inside:
                    pal[ty][tx] = index
                # other tiles keep the galaxy palette

    planet(204, 62, 21, 1, True)
    planet(200, 190, 17, 2, False)

    tiles, entries = {}, []
    for ty in range(32):
        for tx in range(32):
            key = tuple(tuple(px[ty * 8 + y][tx * 8:tx * 8 + 8]) for y in range(8))
            n = tiles.setdefault(key, len(tiles))
            entries.append((n, pal[ty][tx]))
    assert len(tiles) <= 1024 - 64, len(tiles)
    sheet = grid(8, 8 * len(tiles))
    for key, n in tiles.items():
        blit(sheet, key, 0, 8 * n)
    save("deep_space", 8, len(sheet), sheet, DEEP_PALS[0])
    with open(f"{OUT}/deep_space.bin", "wb") as f:
        for n, p in entries:
            # Tiles start at SPACE_TILE_OFFSET; palettes 0, 2 and 3
            f.write(struct.pack("<H", (n + 64) | (0, 2, 3)[p] << 12))
    for i, p in enumerate(DEEP_PALS):
        write_pal(f"deep_space_{i}", p)
    print("deep space:", len(tiles), "tiles")


def write_pal(name, colors):
    with open(f"{OUT}/{name}.pal", "w", newline="\r\n") as f:
        f.write("JASC-PAL\n0100\n16\n" + "".join("%d %d %d\n" % c for c in colors))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for theme in THEMES:
        make_theme(theme)
    make_space()
    make_projectiles()
    make_ui()
    make_hud()
    make_auras()
    make_title()
    make_deep_space()
