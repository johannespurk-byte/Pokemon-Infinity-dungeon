#!/usr/bin/env python3
"""Takes the data of all Pokémon up to Paldea over from a built pokeemerald-expansion project.

Usage: python3 dev_scripts/infinity_dungeon_mons.py PATH_OF_THE_OTHER_PROJECT

The other project must be built, because the values are read from its ROM (pokefirered.gba and
pokefirered.elf). This was written for "Pokémon Gangster Outbreak", which is based on RHH's
pokeemerald-expansion 1.17.2. Other versions may need different offsets below.

Writes, below the root of this project:
  include/constants/infinity_mons.h     constants of the Pokémon (MON_*) and attacks (ATTACK_*)
  src/data/infinity_mons/*.h            values, attacks, learnsets, evolutions, icons, type chart
  graphics/infinity_dungeon/mons/       icons and their palettes
  sound/infinity_cries.inc              cries and the table of them
  sound/direct_sound_samples/cries/     the cries that this project does not have yet
"""
import os, re, shutil, struct, subprocess, sys, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM_BASE = 0x08000000

# struct SpeciesInfo
SPECIES_SIZE = 264
OFF_TYPES, OFF_ABILITIES, OFF_NAME, OFF_CRY, OFF_DEX = 6, 24, 44, 57, 60
OFF_ICON, OFF_ICON_PAL, OFF_FLAGS = 104, 138, 140
OFF_LEVEL_UP, OFF_TEACHABLE, OFF_EVOLUTIONS = 148, 152, 160
NAME_LENGTH = 12
FLAG_SPECIAL = 1 | 2 | 4 | 8                 # restricted, sub-legendary, mythical, ultra beast
FLAG_PARADOX, FLAG_MEGA = 1 << 4, 1 << 6
FLAG_ALOLA, FLAG_GALAR, FLAG_HISUI, FLAG_PALDEA = 1 << 11, 1 << 12, 1 << 13, 1 << 14
NOT_A_FORM = ("TOTEM", "ZEN", "CAP", "GMAX", "MEGA", "STARTER", "BATTLE_BOND")
# struct MoveInfo
MOVE_SIZE = 64
ABILITY_LEVITATE = 26
TARGET_BOTH, TARGET_FOES_AND_ALLY = 6, 11  # order in include/constants/battle.h

DEX_COUNT = 1025
REGIONS = [("KANTO", 151), ("JOHTO", 251), ("HOENN", 386), ("SINNOH", 493), ("EINALL", 649),
           ("KALOS", 721), ("ALOLA", 809), ("GALAR", 898), ("HISUI", 905), ("PALDEA", DEX_COUNT)]
HEAL_EFFECTS = ["RESTORE_HP", "REST", "MORNING_SUN", "SYNTHESIS", "MOONLIGHT", "SOFTBOILED", "ROOST", "SHORE_UP"]
USELESS_EFFECTS = ["DREAM_EATER", "SNORE", "EXPLOSION", "MISTY_EXPLOSION", "FINAL_GAMBIT", "LAST_RESORT", "BELCH",
                   "SYNCHRONOISE", "FUTURE_SIGHT_UNUSED"]
MIN_POWER = 10


def parse_enum(path, prefix):
    """name -> value of an enum or a list of defines. Aliases are resolved."""
    text = re.sub(r"/\*.*?\*/|//[^\n]*", "", open(path, encoding="utf-8").read(), flags=re.S)
    values, number = {}, -1
    for m in re.finditer(r"^\s*(?:#define\s+)?(" + prefix + r"\w+)\s*(?:=?\s*([\w ()+]+?))?\s*(?:,|$)", text, re.M):
        name, expr = m.groups()
        if expr:
            try:
                number = eval(expr, {"__builtins__": {}}, values)
            except (NameError, SyntaxError, TypeError):
                continue
        else:
            number += 1
        values[name] = number
    return values


class Rom:
    def __init__(self, path):
        self.data = open(os.path.join(path, "pokefirered.gba"), "rb").read()
        out = subprocess.run(["arm-none-eabi-nm", os.path.join(path, "pokefirered.elf")],
                             capture_output=True, text=True, check=True).stdout
        self.symbols, self.names = {}, {}
        for line in out.splitlines():
            address, _, name = line.split()[-3:]
            self.symbols[name] = int(address, 16)
            self.names.setdefault(int(address, 16), []).append(name)

    def read(self, address, fmt):
        return struct.unpack_from("<" + fmt, self.data, address - ROM_BASE)

    def u16(self, address):
        return self.read(address, "H")[0]

    def u32(self, address):
        return self.read(address, "I")[0]


def load_charmap(path):
    chars = {}
    for m in re.finditer(r"^'(\\?.)'\s*=\s*([0-9A-F]{2})\s*$", open(path, encoding="utf-8").read(), re.M):
        chars.setdefault(int(m[2], 16), m[1].replace("\\'", "'"))
    return chars


def decode(rom, address, chars, limit):
    text = ""
    for i in range(limit + 1):
        byte = rom.data[address - ROM_BASE + i]
        if byte == 0xFF:
            return text
        text += chars[byte]
    raise ValueError(f"no end of text: {text}")


def write_png(path, width, rows, palette):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    raw = b"".join(b"\0" + bytes(r[x] << 4 | r[x + 1] for x in range(0, width, 2)) for r in rows)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, len(rows), 4, 3, 0, 0, 0))
                + chunk(b"PLTE", bytes(v for c in palette for v in c)) + chunk(b"IDAT", zlib.compress(raw, 9))
                + chunk(b"IEND", b""))


def camel(name):
    return "".join(p.capitalize() for p in name.split("_"))


def write(path, text):
    path = os.path.join(ROOT, path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Written by dev_scripts/infinity_dungeon_mons.py. Do not edit by hand.\n" + text)


def wrap(items, per_line=12):
    return "".join("    " + " ".join(f"{i}," for i in items[n:n + per_line]) + "\n" for n in range(0, len(items), per_line))


class Mon:
    pass


def load_mons(rom, source, chars):
    species = parse_enum(f"{source}/include/constants/species.h", "SPECIES_")
    dex = parse_enum(f"{source}/include/constants/pokedex.h", "NATIONAL_DEX_")
    dex_names = {}
    for name, value in dex.items():
        dex_names.setdefault(value, name[len("NATIONAL_DEX_"):])
    species_names = {}
    for name, value in species.items():
        species_names.setdefault(value, name[len("SPECIES_"):])
    base = rom.symbols["gSpeciesInfo"]
    mons, forms, megas, seen = [], [], {}, set()
    for number in range(1, species["SPECIES_EGG"]):
        address = base + number * SPECIES_SIZE
        dex_number = rom.u16(address + OFF_DEX)
        flags = rom.u32(address + OFF_FLAGS)
        if not 1 <= dex_number <= DEX_COUNT:
            continue
        if flags & FLAG_MEGA:
            # The first one is used if there are several
            if dex_number not in megas:
                mega = megas[dex_number] = Mon()
                mega.icon, mega.icon_pal = rom.u32(address + OFF_ICON), rom.data[address + OFF_ICON_PAL - ROM_BASE] & 7
                mega.stats = list(rom.read(address, "6B"))
                mega.types = [t - 1 for t in rom.read(address + OFF_TYPES, "2B")]
                mega.levitates = ABILITY_LEVITATE in rom.read(address + OFF_ABILITIES, "3H")
            continue
        mon = Mon()
        mon.source, mon.address, mon.dex, mon.flags = number, address, dex_number, flags
        regional = [r for f, r in ((FLAG_ALOLA, "ALOLA"), (FLAG_GALAR, "GALAR"), (FLAG_HISUI, "HISUI"),
                                   (FLAG_PALDEA, "PALDEA")) if flags & f]
        if dex_number not in seen and not regional:
            seen.add(dex_number)
            mon.const = dex_names[dex_number]
            mon.region = next(r for r, last in REGIONS if dex_number <= last)
            mons.append(mon)
        elif regional and not any(re.search(rf"_{w}(_|$)", species_names[number]) for w in NOT_A_FORM):
            mon.const, mon.region = species_names[number], regional[0]
            forms.append(mon)
    mons.sort(key=lambda m: m.dex)
    assert [m.dex for m in mons] == list(range(1, DEX_COUNT + 1))
    mons += forms
    by_source = {m.source: i + 1 for i, m in enumerate(mons)}
    for i, mon in enumerate(mons):
        mon.id = i + 1
        mon.name = decode(rom, mon.address + OFF_NAME, chars, NAME_LENGTH)
        mon.stats = list(rom.read(mon.address, "6B"))  # HP, attack, defense, speed, sp. attack, sp. defense
        mon.types = [t - 1 for t in rom.read(mon.address + OFF_TYPES, "2B")]  # no TYPE_NONE here
        mon.levitates = ABILITY_LEVITATE in rom.read(mon.address + OFF_ABILITIES, "3H")
        mon.icon = rom.u32(mon.address + OFF_ICON)
        mon.icon_pal = rom.data[mon.address + OFF_ICON_PAL - ROM_BASE] & 7
        mon.cry = rom.read(mon.address + OFF_CRY, "H")[0]
        mon.mega = megas.get(mon.dex) if i < DEX_COUNT else None
        mon.special = bool(mon.flags & FLAG_SPECIAL)
        mon.paradox = bool(mon.flags & FLAG_PARADOX)
        mon.pre_evolution = None
        mon.evolutions = []
    return mons, by_source, species


def load_attacks(rom, source, chars):
    effects = parse_enum(f"{source}/include/constants/battle_move_effects.h", "EFFECT_")
    moves = parse_enum(f"{source}/include/constants/moves.h", "MOVE")  # with MOVES_COUNT_*
    names = {}
    for name, value in moves.items():
        if name.startswith("MOVE_"):
            names.setdefault(value, name[len("MOVE_"):])
    heals = {effects["EFFECT_" + e] for e in HEAL_EFFECTS}
    useless = {effects["EFFECT_" + e] for e in USELESS_EFFECTS if "EFFECT_" + e in effects}
    attacks = {}
    for number in range(1, moves["MOVES_COUNT"]):
        address = rom.symbols["gMovesInfo"] + number * MOVE_SIZE
        info = rom.data[address - ROM_BASE:address - ROM_BASE + MOVE_SIZE]
        effect, word, word2 = struct.unpack_from("<HHH", info, 8)
        a = Mon()
        a.number, a.const, a.name = number, names[number], decode(rom, rom.u32(address), chars, 20)
        a.type, a.power, a.target = (word & 31) - 1, word >> 7, word2 >> 7
        a.heals = effect in heals
        a.contact = bool(info[22] & 1)
        a.both, a.all = a.target == TARGET_BOTH, a.target == TARGET_FOES_AND_ALLY
        if a.heals:
            a.power = 0
        elif a.power < MIN_POWER or effect in useless or info[21] & 2:
            continue
        attacks[number] = a
    return attacks


def load_learnsets(rom, mons, attacks):
    for mon in mons:
        mon.level_up, mon.teachable = [], []
        address = rom.u32(mon.address + OFF_LEVEL_UP)
        while address and rom.u16(address) not in (0, 0xFFFF):
            move, level = rom.read(address, "HH")
            if move in attacks and all(m is not attacks[move] for m, _ in mon.level_up):
                mon.level_up.append((attacks[move], level))
            address += 4
        address = rom.u32(mon.address + OFF_TEACHABLE)
        while address and rom.u16(address) not in (0, 0xFFFF):
            move = rom.u16(address)
            if move in attacks:
                mon.teachable.append(attacks[move])
            address += 2


EXTRA_EVOLUTIONS = [("NINCADA", "SHEDINJA", 20, True), ("BASCULIN", "BASCULEGION", 32, False)]


def load_evolutions(rom, source, mons, by_source):
    text = f"{source}/include/constants/pokemon.h"
    conditions, methods = parse_enum(text, "IF_"), parse_enum(text, "EVO_")
    by_dex = {m.dex: m.id for m in reversed(mons)}
    for mon in mons:
        address = rom.u32(mon.address + OFF_EVOLUTIONS)
        while address:
            method, param, target, _, params = rom.read(address, "HHHHI")
            address += 12
            if method == 0xFFFF:
                break
            if method in (methods["EVO_NONE"], methods["EVO_SPLIT_FROM_EVO"]):
                continue
            ids = []
            while params and rom.u16(params) != 0xFFFF:
                ids.append(rom.u16(params))
                params += 8
            # There are no stones, trades or friendship in the dungeon, so those have a fixed level.
            if method == methods["EVO_LEVEL"] and param > 1:
                level, fixed = param, True
            else:
                level, fixed = 18 if conditions["IF_MIN_FRIENDSHIP"] in ids else 32, False
            target_id = by_source.get(target) or by_dex[rom.u16(rom.symbols["gSpeciesInfo"] + target * SPECIES_SIZE + OFF_DEX)]
            if target_id != mon.id and all(t != target_id for t, _, _ in mon.evolutions):
                mon.evolutions.append((target_id, level, fixed))
                mons[target_id - 1].pre_evolution = mon.const
    # Evolutions that the source does not list as such: Shedinja splits off from Nincada,
    # and Basculegion comes from a form of Basculin that the dungeon does not have.
    by_const = {m.const: m for m in mons}
    for base, target, level, fixed in EXTRA_EVOLUTIONS:
        mon, later = by_const[base], by_const[target]
        if all(t != later.id for t, _, _ in mon.evolutions):
            mon.evolutions.append((later.id, level, fixed))
            later.pre_evolution = mon.const
    # The second evolution comes some levels after the first one
    for _ in range(3):
        for mon in mons:
            for target, level, _ in mon.evolutions:
                later = mons[target - 1]
                later.evolutions = [(t, l if fixed else max(l, min(level + 8, 50)), fixed) for t, l, fixed in later.evolutions]


def write_icons(rom, mons, type_names):
    folder = "graphics/infinity_dungeon/mons"
    shutil.rmtree(os.path.join(ROOT, folder), ignore_errors=True)
    os.makedirs(os.path.join(ROOT, folder))
    palettes, text = [], ""
    for i in range(6):
        colors = rom.read(rom.symbols["gMonIconPalettes"] + i * 32, "16H")
        palettes.append([tuple((c >> s & 31) << 3 for s in (0, 5, 10)) for c in colors])
        with open(os.path.join(ROOT, folder, f"palette_{i}.pal"), "w", newline="\r\n") as f:
            f.write("JASC-PAL\n0100\n16\n" + "".join("%d %d %d\n" % c for c in palettes[i]))
        text += f'static const u16 sMonPalette{i}[] = INCGFX_U16("{folder}/palette_{i}.pal", ".gbapal");\n'
    icons = [(mon.const, mon.icon, mon.icon_pal) for mon in mons]
    icons += [(mon.const + "_MEGA", mon.mega.icon, mon.mega.icon_pal) for mon in mons if mon.mega is not None]
    for const, icon, icon_pal in icons:
        tiles = rom.data[icon - ROM_BASE:icon - ROM_BASE + 1024]
        rows = [[0] * 32 for _ in range(64)]
        for i, byte in enumerate(tiles):
            tile, row, column = i // 32, i % 32 // 4, i % 4 * 2
            x, y = tile % 4 * 8 + column, tile // 4 * 8 + row
            rows[y][x], rows[y][x + 1] = byte & 15, byte >> 4
        write_png(os.path.join(ROOT, folder, const.lower() + ".png"), 32, rows, palettes[icon_pal])
        text += f'static const u32 sMonIcon_{camel(const)}[] = INCGFX_U32("{folder}/{const.lower()}.png", ".4bpp");\n'
    text += "\nstatic const struct InfinityMega sMegas[] =\n{\n"
    for mon in mons:
        if mon.mega is not None:
            mega = mon.mega
            hovers = mega.levitates or "TYPE_FLYING" in (type_names[t] for t in mega.types)
            text += (f"    {{MON_{mon.const}, {', '.join(map(str, mega.stats))}, {{{type_names[mega.types[0]]}, {type_names[mega.types[1]]}}}, "
                     f"{'MON_FLAG_HOVERS' if hovers else 0}, {mega.icon_pal}, sMonIcon_{camel(mon.const + '_MEGA')}}},\n")
    text += "};\n"
    write("src/data/infinity_mons/icons.h", text)


def write_cries(rom, source, mons):
    def labels(path):
        text = open(os.path.join(path, "sound/direct_sound_data.inc")).read()
        return dict(re.findall(r'(Cry_\w+)::\s*(?:\.if [^\n]*\s*)?\.incbin "(sound/[^"]*cries/[^"]*)\.bin"', text))
    theirs = labels(source)
    ours = {os.path.basename(p): label for label, p in labels(ROOT).items()}
    samples, table = {}, ""
    for mon in mons:
        label = None
        if mon.cry:
            # The table starts with the cry of the first Pokémon or with an empty one
            address = rom.u32(rom.symbols["gCryTable"] + (mon.cry - 1) * 12 + 4)
            label = next(n for n in rom.names[address] if n in theirs)
        if label is None:
            table += "\tcry Cry_Bulbasaur\n"
            print("no cry:", mon.const)
            continue
        mon.cry_label = label
        path = theirs[label]
        if os.path.basename(path) in ours:
            label = ours[os.path.basename(path)]
        else:
            samples[label] = path
            shutil.copyfile(f"{source}/{path}.wav", f"{ROOT}/{path}.wav")
        table += f"\tcry {label}\n"
    text = "@ Written by dev_scripts/infinity_dungeon_mons.py. Do not edit by hand.\n\n"
    text += "\t.align 2\ngInfinityCryTable:: @ The first entry is the first Pokémon\n" + table + "\n"
    for label, path in samples.items():
        text += f'\t.align 2\n{label}::\n\t.incbin "{path}.bin"\n\n'
    with open(os.path.join(ROOT, "sound/infinity_cries.inc"), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return samples


def write_type_chart(rom, source):
    types = parse_enum(f"{source}/include/constants/pokemon.h", "TYPE_")
    count = 21  # with TYPE_NONE and TYPE_STELLAR
    rows = ""
    for attack in range(1, types["TYPE_FAIRY"] + 1):
        row = []
        for defense in range(1, types["TYPE_FAIRY"] + 1):
            value = rom.u32(rom.symbols["gTypeEffectivenessTable"] + (attack * count + defense) * 4)
            row.append(value * 2 // 4096)
        rows += "    {" + ", ".join(map(str, row)) + "},\n"
    write("src/data/infinity_mons/type_chart.h", f"""// Attacking type by defending type. 2 is normal, 4 very effective, 1 not very effective, 0 no effect.
static const u8 sTypeChart[INFINITY_TYPE_COUNT][INFINITY_TYPE_COUNT] =
{{
{rows}}};
""")
    return rows


def translate(items):
    """Replaces the English names with the ones in infinity_dungeon_names_de.txt."""
    path = os.path.join(ROOT, "dev_scripts/infinity_dungeon_names_de.txt")
    lines = [l.rstrip("\n") for l in open(path, encoding="utf-8") if "=" in l and l[0] != "#"]
    names = dict(l.split("=", 1) for l in lines if not l.startswith("#"))
    for item in items:
        item.name = names.get(item.name, item.name)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    source = sys.argv[1]
    rom = Rom(os.environ.get("ROM_FOLDER", source))
    chars = load_charmap(f"{source}/charmap.txt")
    mons, by_source, _ = load_mons(rom, source, chars)
    attacks = load_attacks(rom, source, chars)
    load_learnsets(rom, mons, attacks)
    load_evolutions(rom, source, mons, by_source)

    used = {a.number for m in mons for a in [x for x, _ in m.level_up] + m.teachable}
    attacks = [a for a in attacks.values() if a.number in used]
    for i, a in enumerate(attacks):
        a.id = i + 1

    translate(mons + attacks)

    text = "#ifndef GUARD_CONSTANTS_INFINITY_MONS_H\n#define GUARD_CONSTANTS_INFINITY_MONS_H\n\n"
    text += "// Up to MON_%s the numbers are those of the National Pokédex. The regional forms follow.\n" % mons[DEX_COUNT - 1].const
    text += "#define MON_NONE 0\n" + "".join(f"#define MON_{m.const} {m.id}\n" for m in mons)
    text += f"\n#define MON_COUNT {len(mons) + 1}\n\n#define ATTACK_NONE 0\n"
    text += "".join(f"#define ATTACK_{a.const} {a.id}\n" for a in attacks)
    text += f"\n#define ATTACK_COUNT {len(attacks) + 1}\n\n#endif // GUARD_CONSTANTS_INFINITY_MONS_H\n"
    write("include/constants/infinity_mons.h", text)

    text = "const struct InfinityAttack gInfinityAttacks[ATTACK_COUNT] =\n{\n    [ATTACK_NONE] = {_(\"\"), 0, TYPE_NORMAL, 0},\n"
    type_names = {v - 1: k for k, v in parse_enum(f"{source}/include/constants/pokemon.h", "TYPE_").items() if k != "TYPE_NONE"}
    for a in attacks:
        flags = [f for f, on in (("ATTACK_FLAG_HEALS", a.heals), ("ATTACK_FLAG_CONTACT", a.contact),
                                 ("ATTACK_FLAG_BOTH", a.both), ("ATTACK_FLAG_ALL", a.all)) if on]
        text += f'    [ATTACK_{a.const}] = {{_("{a.name}"), {min(a.power, 255)}, {type_names[a.type]}, {" | ".join(flags) or 0}}},\n'
    write("src/data/infinity_mons/attacks.h", text + "};\n")

    text = ""
    for m in mons:
        text += f"static const struct InfinityLevelUpAttack sLevelUp_{camel(m.const)}[] =\n{{\n"
        text += "".join(f"    {{ATTACK_{a.const}, {level}}},\n" for a, level in m.level_up) + "    {ATTACK_NONE, 0},\n};\n"
        text += f"static const u16 sTeachable_{camel(m.const)}[] =\n{{\n"
        text += wrap([f"ATTACK_{a.const}" for a in m.teachable] + ["ATTACK_NONE"], 6) + "};\n"
    write("src/data/infinity_mons/learnsets.h", text)

    text = "static const struct InfinityEvolution sNoEvolutions[] = {{MON_NONE, 0}};\n"
    for m in mons:
        if m.evolutions:
            entries = [f"{{MON_{mons[t - 1].const}, {level}}}" for t, level, _ in m.evolutions] + ["{MON_NONE, 0}"]
            text += f"static const struct InfinityEvolution sEvolutions_{camel(m.const)}[] = {{{', '.join(entries)}}};\n"
    write("src/data/infinity_mons/evolutions.h", text)

    text = "const struct InfinityMon gInfinityMons[MON_COUNT] =\n{\n    [MON_NONE] = {_(\"\"), 1, 1, 1, 1, 1, 1, {TYPE_NORMAL, TYPE_NORMAL}, REGION_ANY, 0, 0, MON_NONE, sMonIcon_Bulbasaur, sLevelUp_Bulbasaur, sTeachable_Bulbasaur, sNoEvolutions},\n"
    for m in mons:
        c = camel(m.const)
        flags = [f for f, on in (("MON_FLAG_HOVERS", m.levitates or "TYPE_FLYING" in (type_names[t] for t in m.types)),
                                 ("MON_FLAG_SPECIAL", m.special), ("MON_FLAG_MEGA", m.mega is not None),
                                 ("MON_FLAG_PARADOX", m.paradox)) if on]
        text += (f'    [MON_{m.const}] = {{_("{m.name}"), {", ".join(map(str, m.stats))}, '
                 f'{{{type_names[m.types[0]]}, {type_names[m.types[1]]}}}, REGION_{m.region}, {" | ".join(flags) or 0}, {m.icon_pal}, '
                 f'MON_{m.pre_evolution or "NONE"}, '
                 f'sMonIcon_{c}, sLevelUp_{c}, sTeachable_{c}, {"sEvolutions_" + c if m.evolutions else "sNoEvolutions"}}},\n')
    write("src/data/infinity_mons/mons.h", text + "};\n")

    write_icons(rom, mons, type_names)
    samples = write_cries(rom, source, mons)
    chart = write_type_chart(rom, source)

    print(len(mons), "Pokémon,", len(mons) - DEX_COUNT, "regional forms,", len(attacks), "attacks,", len(samples), "new cries")
    print("forms:", *[m.const for m in mons[DEX_COUNT:]])
    print("special:", *[m.const for m in mons if m.special])
    print("mega:", sum(m.mega is not None for m in mons))
    print("cries with another name:", *[f"{m.const}={m.cry_label}" for m in mons if hasattr(m, "cry_label")
                                        and m.cry_label[4:].lower() != m.const.replace("_", "").lower()][:80])
    line = {}
    for m in reversed(mons * 3):
        line[m.id] = {a.number for a, _ in m.level_up} | {a.number for a in m.teachable}
    def total(m):
        own = {a.number for a, _ in m.level_up} | {a.number for a in m.teachable}
        return own | max((total(mons[t - 1]) for t, _, _ in m.evolutions), key=len, default=set())
    print("largest attack pool:", max((len(total(m)), m.const) for m in mons), "smallest:", sorted((len(total(m)), m.const) for m in mons)[:8])
    print("longest names:", sorted((m.name for m in mons), key=len)[-4:], sorted((a.name for a in attacks), key=len)[-6:])
    print("evolutions:", [(m.const, [(mons[t - 1].const, l) for t, l, _ in m.evolutions]) for m in mons
                          if m.const in ("EEVEE", "RHYHORN", "RHYDON", "WURMPLE", "GOLBAT", "PIKACHU", "SLOWPOKE", "NINCADA", "TYROGUE", "DREEPY", "GIMMIGHOUL", "KUBFU", "APPLIN")])
    print(chart)


if __name__ == "__main__":
    main()
