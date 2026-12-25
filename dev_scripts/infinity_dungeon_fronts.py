#!/usr/bin/env python3
"""Takes the large pictures and the walking ones of all Pokémon over from a pokeemerald-expansion project.

Usage: python3 dev_scripts/infinity_dungeon_fronts.py PATH_OF_THE_OTHER_PROJECT

Run it after infinity_dungeon_mons.py. The other project does not have to be built and is not changed.
The Pokémon are recognized by their icons, so both projects must have the same ones. Needs Pillow.

Writes, below the root of this project:
  graphics/infinity_dungeon/fronts/     the large pictures (64x64, two frames), with their colors
  graphics/infinity_dungeon/walks/      the walking ones: two frames each for down, up, left, and right if it is
                                        not the mirrored left. 32x32, or 64x64 for some legendary Pokémon
  src/data/infinity_mons/fronts.h       the tables of them
"""
import glob, os, re, shutil, sys
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ICONS = "graphics/infinity_dungeon/mons"
FRONTS = "graphics/infinity_dungeon/fronts"
WALKS = "graphics/infinity_dungeon/walks"
WALK_FEET = 61  # Large walking pictures are moved down to this line, as they have much empty space below
SIZE = 64


def read_pixels(path):
    image = Image.open(path)
    assert image.mode == "P", path
    return image.size, bytes(image.tobytes())


def read_palette(path):
    lines = open(path).read().split("\n")[3:19]
    return [int(v) for line in lines for v in line.split()[:3]]


def camel(name):
    return "".join(p.capitalize() for p in name.split("_"))


def make_walk(folder, path):
    """Puts the frames below each other. Returns the flags for the table."""
    (width, height), pixels = read_pixels(f"{folder}/overworld.png")
    count = width // height
    assert height in (32, 64) and count in (6, 8) and max(pixels) < 16, folder
    image = Image.frombytes("P", (width, height), pixels)
    shape = Image.frombytes("L", (width, height), bytes(255 if p else 0 for p in pixels))
    down = max(WALK_FEET - shape.getbbox()[3], 0) if height == 64 else 0
    result = Image.new("P", (height, height * count))
    for i in range(count):
        frame = image.crop((i * height, 0, (i + 1) * height, height - down))
        result.paste(frame, (0, i * height + down))
    result.putpalette(read_palette(f"{folder}/overworld_normal.pal"))
    result.save(path, bits=4)
    return [f for f, on in (("WALK_BIG", height == 64), ("WALK_RIGHT", count == 8)) if on]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folders = {}
    for path in sorted(glob.glob(f"{sys.argv[1]}/graphics/pokemon/**/icon*.png", recursive=True)):
        folders.setdefault(read_pixels(path), os.path.dirname(path))

    text = open(f"{ROOT}/include/constants/infinity_mons.h", encoding="utf-8").read()
    names = [n for n, v in re.findall(r"#define MON_(\w+) (\d+)\n", text) if n not in ("NONE", "COUNT")]
    icons = open(f"{ROOT}/src/data/infinity_mons/icons.h", encoding="utf-8").read()
    megas = [n + "_MEGA" for n in re.findall(r"^    \{MON_(\w+), ", icons, re.M)]
    shutil.rmtree(f"{ROOT}/{FRONTS}", ignore_errors=True)
    os.makedirs(f"{ROOT}/{FRONTS}")
    shutil.rmtree(f"{ROOT}/{WALKS}", ignore_errors=True)
    os.makedirs(f"{ROOT}/{WALKS}")
    pictures = table = mega_table = walk_table = mega_walk_table = ""
    without = []
    for name in names + megas:
        folder = folders.get(read_pixels(f"{ROOT}/{ICONS}/{name.lower()}.png"))
        if folder is None:
            sys.exit(f"no icon like that of {name} in the other project")
        path = next(p for p in (f"{folder}/anim_front.png", f"{folder}/front.png") if os.path.exists(p))
        (width, height), pixels = read_pixels(path)
        assert width == SIZE and height in (SIZE, SIZE * 2) and max(pixels) < 16, path
        if height == SIZE: # Only one frame
            pixels *= 2
        image = Image.frombytes("P", (SIZE, SIZE * 2), pixels)
        image.putpalette(read_palette(f"{folder}/normal.pal"))
        path = f"{FRONTS}/{name.lower()}.png"
        image.save(f"{ROOT}/{path}", bits=4)
        pictures += f'static const u32 sMonFront_{camel(name)}[] = INCGFX_U32("{path}", ".4bpp.lz");\n'
        pictures += f'static const u16 sMonFrontPal_{camel(name)}[] = INCGFX_U16("{path}", ".gbapal");\n'
        entry = f"{{sMonFront_{camel(name)}, sMonFrontPal_{camel(name)}}},\n"
        if name in megas:
            mega_table += "    " + entry
        else:
            table += f"    [MON_{name}] = " + entry
        if os.path.exists(f"{folder}/overworld.png"):
            path = f"{WALKS}/{name.lower()}.png"
            flags = make_walk(folder, f"{ROOT}/{path}")
            pictures += f'static const u32 sMonWalk_{camel(name)}[] = INCGFX_U32("{path}", ".4bpp.lz");\n'
            pictures += f'static const u16 sMonWalkPal_{camel(name)}[] = INCGFX_U16("{path}", ".gbapal");\n'
            entry = f"{{sMonWalk_{camel(name)}, sMonWalkPal_{camel(name)}, {' | '.join(flags) or 0}}},\n"
        else:
            without.append(name)
            entry = "{NULL, NULL, 0},\n"
        if name in megas:
            mega_walk_table += "    " + entry
        else:
            walk_table += f"    [MON_{name}] = " + entry
    first = camel(names[0])
    with open(f"{ROOT}/src/data/infinity_mons/fronts.h", "w", encoding="utf-8", newline="\n") as f:
        f.write("// Written by dev_scripts/infinity_dungeon_fronts.py. Do not edit by hand.\n" + pictures
                + "\nstatic const struct InfinityMonFront sMonFronts[MON_COUNT] =\n{\n"
                + f"    [MON_NONE] = {{sMonFront_{first}, sMonFrontPal_{first}}},\n" + table + "};\n"
                + "\n// In the order of sMegas\nstatic const struct InfinityMonFront sMegaFronts[ARRAY_COUNT(sMegas)] =\n{\n" + mega_table + "};\n"
                + "\n// NULL for those without walking pictures\nstatic const struct InfinityMonWalk sMonWalks[MON_COUNT] =\n{\n" + walk_table + "};\n"
                + "\nstatic const struct InfinityMonWalk sMegaWalks[ARRAY_COUNT(sMegas)] =\n{\n" + mega_walk_table + "};\n")
    print("no walking pictures:", *without)
    print(len(names), "pictures and", len(megas), "of mega evolutions")


if __name__ == "__main__":
    main()
