#!/usr/bin/env python3
"""Makes the pictures of enemies, helpers and other Pokémon on the floor from the walking ones.

Usage: python3 dev_scripts/infinity_dungeon_actors.py

Run it after infinity_dungeon_fronts.py. There are only 16 sprite palettes, so all of them share 6 palettes that are
worked out here to fit as well as possible. Needs Pillow and numpy.

Writes, below the root of this project:
  graphics/infinity_dungeon/actors/     the pictures and the 6 palettes. 6 frames like the walking pictures, 8 with
                                        own ones for the right, or the 2 of the icon if there are no walking pictures
  src/data/infinity_mons/actors.h       the tables of them
"""
import glob, os, re, shutil
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDER = "graphics/infinity_dungeon"
ACTORS = FOLDER + "/actors"
PALETTES, COLORS, SIZE = 6, 15, 32
TO_LMS = np.array([[.4122214708, .2119034982, .0883024619], [.5363325363, .6806995451, .2817188376], [.0514459929, .1073969566, .6299787005]])
TO_LAB = np.array([[.2104542553, 1.9779984951, .0259040371], [.7936177850, -2.4285922050, .7827717662], [-.0040720468, .4505937099, -.8086757660]])


def to_lab(rgb):
    """Oklab, where distances are close to what the eye sees"""
    c = np.asarray(rgb, float) / 255
    c = np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
    return np.cbrt(c @ TO_LMS) @ TO_LAB


def to_rgb(lab):
    """With the 32 steps of the console"""
    c = np.clip((lab @ np.linalg.inv(TO_LAB)) ** 3 @ np.linalg.inv(TO_LMS), 0, 1)
    c = np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)
    return np.round(c * 31).astype(int) * 8


def read_palette(path):
    return np.array([[int(v) for v in line.split()] for line in open(path).read().split("\n")[4:19]])


class Picture:
    """Pixels are 0 for nothing, or the number of the color + 1"""
    def __init__(self, pixels, colors):
        used, inverse = np.unique(pixels, return_inverse=True)
        counts = np.bincount(inverse.ravel())
        solid = used != 0
        lut = np.zeros(len(used), int)
        lut[solid] = np.arange(1, solid.sum() + 1)
        self.pixels = lut[inverse].reshape(pixels.shape)
        self.lab = to_lab(np.asarray(colors)[used[solid]])
        self.weights = counts[solid] / counts[solid].sum()

    def match(self, palette):
        distances = ((self.lab[:, None] - palette[None]) ** 2).sum(2)
        return (distances.min(1) * self.weights).sum(), distances.argmin(1)


def load(path):
    image = Image.open(path)
    return np.array(image), np.array((image.getpalette() + [0] * 48)[:48]).reshape(16, 3)


def shrink(pixels, colors):
    """64x64 frames to 32x32. All frames of a Pokémon keep the same scale and the line of the feet."""
    count = len(pixels) // 64
    frames = np.pad(pixels.reshape(count, 64, 64), ((0, 0), (32, 32), (32, 32)))
    ys, xs = np.where(frames.max(0) != 0)
    left, right, top, bottom = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
    side = max(right - left, bottom - top, SIZE)
    center = (left + right) / 2
    box = (center - side / 2, bottom - side, center + side / 2, bottom)
    rgba = np.concatenate([colors[frames], ((frames != 0) * 255)[..., None]], 3).astype(np.uint8)
    small = [np.array(Image.fromarray(f, "RGBA").convert("RGBa").resize((SIZE, SIZE), Image.HAMMING, box).convert("RGBA")) for f in rgba]
    small = np.concatenate(small)
    solid = small[..., 3] >= 110
    all_colors, inverse = np.unique(small[solid][:, :3], axis=0, return_inverse=True)
    result = np.zeros(solid.shape, int)
    result[solid] = inverse.ravel() + 1
    return result, np.concatenate([[[0, 0, 0]], all_colors])


def fit(pictures, palette):
    x = np.concatenate([p.lab for p in pictures])
    w = np.concatenate([p.weights for p in pictures])
    for _ in range(15):
        nearest = ((x[:, None] - palette[None]) ** 2).sum(2).argmin(1)
        for i in range(COLORS):
            own = nearest == i
            if own.any():
                palette[i] = (x[own] * w[own, None]).sum(0) / w[own].sum()
            else:  # Not in use, so it goes where the error is largest
                palette[i] = x[(((x - palette[nearest]) ** 2).sum(1) * w).argmax()]
    return palette


def best(picture, palettes):
    return min((picture.match(p)[0], i) for i, p in enumerate(palettes))


def find_palettes(pictures):
    start = [to_lab(read_palette(f"{ROOT}/{FOLDER}/mons/palette_{i}.pal")) for i in range(PALETTES)]
    random, result = np.random.default_rng(1), None
    for attempt in range(4):
        palettes = [p + (random.normal(0, .02, p.shape) if attempt else 0) for p in start]
        for _ in range(25):
            choices = [best(p, palettes) for p in pictures]
            worst = [pictures[i] for i in sorted(range(len(pictures)), key=lambda i: -choices[i][0])[:60]]
            groups = [[p for p, c in zip(pictures, choices) if c[1] == i] for i in range(PALETTES)]
            palettes = [fit(g if len(g) > 14 else worst, p) for g, p in zip(groups, palettes)]
        palettes = [to_rgb(p) for p in palettes]
        error = np.mean([best(p, [to_lab(q) for q in palettes])[0] for p in pictures])
        if result is None or error < result[0]:
            result = error, palettes
    return result[1]


def camel(name):
    return "".join(p.capitalize() for p in name.split("_"))


def main():
    text = open(f"{ROOT}/include/constants/infinity_mons.h", encoding="utf-8").read()
    names = [n for n, v in re.findall(r"#define MON_(\w+) (\d+)\n", text) if n not in ("NONE", "COUNT")]
    icons = open(f"{ROOT}/src/data/infinity_mons/icons.h", encoding="utf-8").read()
    megas = [n + "_MEGA" for n in re.findall(r"^    \{MON_(\w+), ", icons, re.M)]
    pictures, flags, walks = {}, {}, []
    for name in names + megas:
        path = f"{ROOT}/{FOLDER}/walks/{name.lower()}.png"
        flags[name] = 0
        if os.path.exists(path):
            pixels, colors = load(path)
            walks.append(name)
            if pixels.shape[1] == 64:
                pixels, colors = shrink(pixels, colors)
            if len(pixels) == SIZE * 8:
                flags[name] = "ACTOR_RIGHT"
        else:
            pixels, colors = load(f"{ROOT}/{FOLDER}/mons/{name.lower()}.png")
            flags[name] = "ACTOR_ICON"
        pictures[name] = Picture(pixels, colors)
    palettes = find_palettes([pictures[n] for n in walks])

    shutil.rmtree(f"{ROOT}/{ACTORS}", ignore_errors=True)
    os.makedirs(f"{ROOT}/{ACTORS}")
    out, table, mega_table = "", "", ""
    for i, palette in enumerate(palettes):
        with open(f"{ROOT}/{ACTORS}/palette_{i}.pal", "w", newline="\r\n") as f:
            f.write("JASC-PAL\n0100\n16\n0 0 0\n" + "".join("%d %d %d\n" % tuple(c) for c in palette))
        out += f'static const u16 sActorPalette{i}[] = INCGFX_U16("{ACTORS}/palette_{i}.pal", ".gbapal");\n'
    labs = [to_lab(p) for p in palettes]
    for name in names + megas:
        picture = pictures[name]
        number = best(picture, labs)[1]
        lut = np.concatenate([[0], picture.match(labs[number])[1] + 1])
        image = Image.fromarray(lut[picture.pixels].astype(np.uint8), "P")
        image.putpalette([0, 0, 0] + palettes[number].ravel().tolist())
        path = f"{ACTORS}/{name.lower()}.png"
        image.save(f"{ROOT}/{path}", bits=4)
        out += f'static const u32 sActor_{camel(name)}[] = INCGFX_U32("{path}", ".4bpp");\n'
        entry = f"{{sActor_{camel(name)}, {number}, {flags[name]}}},\n"
        if name in megas:
            mega_table += "    " + entry
        else:
            table += f"    [MON_{name}] = " + entry
    with open(f"{ROOT}/src/data/infinity_mons/actors.h", "w", encoding="utf-8", newline="\n") as f:
        f.write("// Written by dev_scripts/infinity_dungeon_actors.py. Do not edit by hand.\n" + out
                + "\nstatic const struct InfinityActor sActors[MON_COUNT] =\n{\n"
                + f"    [MON_NONE] = {{sActor_{camel(names[0])}, 0, 0}},\n" + table + "};\n"
                + "\n// In the order of sMegas\nstatic const struct InfinityActor sMegaActors[ARRAY_COUNT(sMegas)] =\n{\n" + mega_table + "};\n")
    print(len(pictures), "pictures,", len(pictures) - len(walks), "of them icons")


if __name__ == "__main__":
    main()
