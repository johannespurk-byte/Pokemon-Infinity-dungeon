#!/usr/bin/env python3
"""Writes the original music of the Infinity Dungeon as MIDI files.

Run from the root of the repository. The instruments are those of
sound/voicegroups/infinity_dungeon.inc. Everything loops from the first bar after the
intro. Lengths are in 16th notes, so a bar is 16 long.

The sound is meant for space: synthesizers, a choir, slow vibrato on the leads, long echoes
and twinkling stars on the square channels of the Game Boy, which leave the 5 sample
channels to the rest.
"""
import re
import struct

OUT = "sound/songs/midi"
STEP = 6  # ticks per 16th; 24 ticks per quarter note
NOTE = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}

DRUMS, PIANO, STRINGS, HORN, TRUMPET, HARP, BELL, GLOCK, SYNTH_BASS, BASS, CHOIR, KEYS, ORGAN, TIMPANI, GUITAR, \
    SQUARE_LEAD, SQUARE1, SQUARE2, WAVE, NOISE, FLUTE, PIZZICATO, XYLOPHONE = range(23)
KICK, SNARE, CLAP, HAT, OPEN_HAT, TOM_LOW, TOM, CRASH = 36, 38, 39, 42, 46, 41, 45, 55


def key(name):
    m = re.fullmatch(r"([A-G])([#b]?)(\d)", name)
    return NOTE[m[1]] + {"#": 1, "b": -1, "": 0}[m[2]] + 12 * (int(m[3]) + 1)


CHORDS = {"": (0, 4, 7), "m": (0, 3, 7), "maj7": (0, 4, 7, 11), "m7": (0, 3, 7, 10), "sus4": (0, 5, 7), "add9": (0, 4, 7, 14),
          "madd9": (0, 3, 7, 14), "7": (0, 4, 7, 10)}


def chord(name):
    m = re.fullmatch(r"([A-G][#b]?)(.*)", name)
    root = key(m[1] + "0") % 12
    return root, CHORDS[m[2]]


class Song:
    def __init__(self, name, bpm, sig_bars, chords):
        self.name, self.bpm, self.chords = name, bpm, chords.split()
        assert len(self.chords) == sig_bars, (name, len(self.chords))
        self.tracks = []

    def track(self, program, volume, pan=64, mod=0):
        """mod: depth of a slow vibrato"""
        t = dict(program=program, volume=volume, pan=pan, mod=mod, notes=[])
        self.tracks.append(t)
        return t

    def melody(self, program, volume, text, pan=64, transpose=0, velocity=104, gate=.94, start=0, mod=0):
        t = self.track(program, volume, pan, mod)
        pos = start * 16
        for bar, line in enumerate(text.strip().split("|")):
            begin = pos
            for item in line.split():
                n, length = item.split(":")
                length = int(length)
                if n != "r":
                    accent = 8 if pos % 16 == 0 else 0
                    t["notes"].append((pos, length * gate, key(n) + transpose, velocity + accent))
                pos += length
            assert pos - begin == 16, (self.name, "bar", bar + 1, pos - begin)
        assert pos <= 16 * len(self.chords), self.name
        return t

    def echo(self, t, delay, volume, program=None, pan=90):
        """A quiet copy that comes a little later."""
        end = 16 * len(self.chords)
        e = self.track(t["program"] if program is None else program, volume, pan, t["mod"])
        e["notes"] = [(p + delay, l, k, v) for p, l, k, v in t["notes"] if p + delay + l < end]

    def arp(self, program, volume, pattern, low, pan=64, step=2, velocity=84, bars=None, gate=.8):
        """pattern holds the index of a chord tone for each step; '.' is a rest."""
        t = self.track(program, volume, pan)
        for bar, name in enumerate(self.chords):
            if bars and bar not in bars:
                continue
            root, tones = chord(name)
            scale = [root + tone + 12 * octave for octave in range(4) for tone in tones]
            while scale[0] < low - 12 + 12 and scale[0] + 12 <= low + 11:
                scale = [s + 12 for s in scale]
            for i, c in enumerate(pattern):
                if c != ".":
                    t["notes"].append((bar * 16 + i * step, step * gate, scale[int(c)], velocity + (10 if i % 8 == 0 else 0)))

    def pad(self, program, volume, low, voices=2, pan=64, velocity=80, bars=None):
        """Held chords. Each voice moves as little as possible."""
        last = None
        tracks = [self.track(program, volume, pan)]
        for bar, name in enumerate(self.chords):
            if bars and bar not in bars:
                last = None
                continue
            root, tones = chord(name)
            tones = tones[1:3] if voices == 2 else tones[:3]  # The bass has the root
            options = [[(root + t) % 12 + 12 * o for o in range(3, 8) if low <= (root + t) % 12 + 12 * o < low + 16] for t in tones]
            if last is None:
                keys = [o[0] for o in options]
            else:
                keys = [min(o, key=lambda k: min(abs(k - l) for l in last)) for o in options]
            last = keys
            for k in keys:
                tracks[0]["notes"].append((bar * 16, 15.6, k, velocity))

    def stars(self, program, volume, low, pan=64, per_bar=3, velocity=84, seed=7, bars=None):
        """Short high notes of the chord at uneven places, each with a quieter repeat like an echo."""
        t = self.track(program, volume, pan)
        x = seed
        for bar, name in enumerate(self.chords):
            if bars and bar not in bars:
                continue
            root, tones = chord(name)
            scale = sorted((root + tone) % 12 + 12 * o for o in range(3, 9) for tone in tones
                           if low <= (root + tone) % 12 + 12 * o < low + 19)
            used = set()
            for _ in range(per_bar):
                x = (x * 1103515245 + 12345) & 0x7FFFFFFF
                step = (x >> 8) % 13
                if step in used:
                    continue
                used.add(step)
                k = scale[(x >> 16) % len(scale)]
                t["notes"].append((bar * 16 + step, 1.5, k, velocity))
                t["notes"].append((bar * 16 + step + 3, 1.5, k, velocity // 2))

    def bass(self, program, volume, pattern, low=28, velocity=100, bars=None, pan=64):
        """pattern: 1 root, 5 fifth, 8 octave, - holds the note before, . is a rest"""
        t = self.track(program, volume, pan)
        for bar, name in enumerate(self.chords):
            if bars and bar not in bars:
                continue
            root, tones = chord(name)
            while root < low:
                root += 12
            i = 0
            while i < 16:
                c = pattern[i]
                j = i + 1
                while j < 16 and pattern[j] == "-":
                    j += 1
                if c in "158":
                    k = root + {"1": 0, "5": 7, "8": 12}[c]
                    t["notes"].append((bar * 16 + i, (j - i) * .9, k, velocity))
                i = j

    def drums(self, volume, lines, fill=None, bars=None, every4=None):
        """lines: {drum: 16 steps}, x loud, o soft. fill replaces them in every 8th bar, every4 in every other 4th."""
        t = self.track(DRUMS, volume)
        for bar in range(len(self.chords)):
            if bars and bar not in bars:
                continue
            use = fill if fill and bar % 8 == 7 else every4 if every4 and bar % 4 == 3 else lines
            if bar % 8 == 0 and fill:
                t["notes"].append((bar * 16, 4, CRASH, 80))
            for drum, steps in use.items():
                for i, c in enumerate(steps):
                    if c in "xo":
                        t["notes"].append((bar * 16 + i, .9, drum, 108 if c == "x" else 66))

    def save(self):
        end = 16 * len(self.chords) * STEP
        assert len(self.tracks) <= 10, self.name

        def vlq(n):
            out = [n & 0x7F]
            while n > 0x7F:
                n >>= 7
                out.append(n & 0x7F | 0x80)
            return bytes(reversed(out))

        def chunk(events):
            data, now = b"", 0
            for time, _, e in sorted(events, key=lambda e: e[:2]):
                data += vlq(time - now) + e
                now = time
            return b"MTrk" + struct.pack(">I", len(data)) + data

        tempo = round(60000000 / (self.bpm * FASTER))
        meta = [(0, 0, b"\xFF\x58\x04\x04\x02\x18\x08"), (0, 1, b"\xFF\x51\x03" + tempo.to_bytes(3, "big")),
                (0, 2, b"\xFF\x06\x01["), (end, 0, b"\xFF\x06\x01]"), (end, 9, b"\xFF\x2F\x00")]
        chunks = [chunk(meta)]
        for ch, t in enumerate(self.tracks):
            c = ch if ch < 9 else ch + 1
            ev = [(0, 0, bytes((0xC0 | c, t["program"]))), (0, 1, bytes((0xB0 | c, 7, t["volume"]))), (0, 2, bytes((0xB0 | c, 10, t["pan"])))]
            if t["mod"]:
                ev += [(0, 3, bytes((0xB0 | c, 21, 10))), (0, 3, bytes((0xB0 | c, 1, t["mod"])))]  # Slow LFO
            busy = {}
            for pos, length, k, v in sorted(t["notes"]):
                on, off = round(pos * STEP), min(round((pos + length) * STEP), end - 1)
                if busy.get(k, -1) > on:  # Never overlap the same key
                    continue
                assert 0 < off - on and 12 <= k < 120, (self.name, pos, length, k)
                busy[k] = off
                ev += [(on, 5, bytes((0x90 | c, k, min(v, 127)))), (off, 4, bytes((0x80 | c, k, 0)))]
            ev.append((end, 9, b"\xFF\x2F\x00"))
            chunks.append(chunk(ev))
        with open(f"{OUT}/mus_infinity_{self.name}.mid", "wb") as f:
            f.write(b"MThd" + struct.pack(">IHHH", 6, 1, len(chunks), 24) + b"".join(chunks))


# Techno for every floor: the kick on each beat, a clap on 2 and 4, the open hat on the offbeat and closed hats
# between them. So that there are seldom more than two drums at once, which leaves channels to the rest.
BEAT = {KICK: "x...x...x...x...", CLAP: "....x.......x...", HAT: ".o.o.o.o.o.o.o.o", OPEN_HAT: "..x...x...x...x."}
# Every 4th bar the kick doubles at the end, and a snare roll leads into every 8th
BEAT2 = {KICK: "x...x...x...x.xx", CLAP: "....x.......x...", HAT: ".o.o.o.o.o.o.o.o", OPEN_HAT: "..x...x...x...x."}
FILL = {KICK: "x...x...x...x...", SNARE: "..o...o.x.x.xxxx", CLAP: "....x.......x...", HAT: ".o.o.o.o........"}
ROLL = ".111.181.111.185"  # Rolling bass: three 16ths after each kick
PUMP = ROLL
BOSS_BEAT = {KICK: "x...x...x...x.x.", CLAP: "....x.......x...", HAT: ".o.o.o.o.o.o.o.o", OPEN_HAT: "..x...x...x...x.",
             SNARE: "..............oo"}
BOSS_FILL = {KICK: "x...x...x.x.x.x.", SNARE: "x.o.x.o.x.xxxxxx", HAT: ".o.o.o.o........"}
FASTER = 1.07  # Everything a little faster than the tempo written down
# For legendary Pokémon: half-time drums with toms, and a tom roll into every 8th bar
EPIC_BEAT = {KICK: "x.....x...x.....", SNARE: "....x.......x...", TOM_LOW: "..........o...o.", OPEN_HAT: "..x...x...x...x."}
EPIC_FILL = {KICK: "x.......x.......", TOM: "x.x.x.x.........", TOM_LOW: "........x.x.xoxx", SNARE: "............xxxx"}


def title():
    s = Song("title", 140, 18, "Dm Dm  Dm Bb F C Dm Bb Gm A  Bb C Dm F Gm A Dm Dm")
    lead = s.melody(KEYS, 96, """A4:4 D5:8 E5:2 F5:2 | F5:6 E5:2 D5:8 | C5:4 F5:8 G5:2 A5:2 | G5:12 E5:4
        | A5:6 G5:2 F5:4 E5:4 | D5:4 F5:4 Bb5:8 | A5:4 G5:4 D5:4 G5:4 | E5:8 C#5:8
        | D5:6 F5:2 Bb5:8 | C6:4 Bb5:4 G5:8 | A5:12 F5:4 | C5:4 F5:4 A5:8
        | Bb5:6 A5:2 G5:8 | A5:6 G5:2 E5:8 | D5:16 | r:16""", start=2, mod=6)
    s.echo(lead, 3, 40, WAVE)
    s.pad(CHOIR, 66, 55)
    s.bass(SYNTH_BASS, 94, PUMP, 33)
    s.arp(SQUARE2, 46, "01234321", 62, pan=40)
    s.stars(SQUARE1, 40, 76, pan=92)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def meteor():
    s = Song("meteor", 162, 16, "Em Em C D Em G Am B  C D Em Em C D B B")
    lead = s.melody(SQUARE_LEAD, 70, """E4:3 G4:3 B4:6 A4:2 G4:2 | F#4:6 G4:2 E4:8 | E4:3 G4:3 C5:6 B4:2 A4:2 | A4:6 F#4:2 D4:8
        | B4:3 E5:3 G5:6 F#5:2 E5:2 | D5:6 B4:2 G4:8 | C5:4 B4:4 A4:4 E5:4 | D#5:8 F#5:4 B4:4
        | E5:12 G5:4 | F#5:12 A5:4 | G5:8 E5:8 | r:4 B4:4 E5:4 G5:4
        | E5:6 D5:2 C5:8 | D5:6 E5:2 F#5:8 | D#5:12 B4:4 | r:16""", mod=5)
    s.echo(lead, 3, 30, SQUARE1, pan=96)
    s.pad(CHOIR, 54, 52)
    s.bass(SYNTH_BASS, 98, PUMP, 28)
    s.arp(SQUARE2, 42, "0120120134010120", 64, step=1, pan=40)
    s.arp(WAVE, 44, "2...1...2...3...", 52, step=1, pan=88, gate=2.5)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def moon():
    s = Song("moon", 142, 16, "Amadd9 F C G Am F Dm E  F G Em Am F G Am Am".replace("Amadd9", "Am"))
    bell = s.melody(BELL, 80, """E5:8 B4:8 | C5:12 A4:4 | G4:8 E5:8 | D5:16
        | E5:6 G5:2 A5:8 | F5:8 C5:8 | D5:6 E5:2 F5:4 A5:4 | G#5:8 E5:8
        | A5:12 G5:4 | B5:8 G5:8 | G5:6 F5:2 E5:8 | C5:16
        | F5:4 E5:4 C5:4 A4:4 | B4:8 D5:8 | E5:16 | r:16""")
    s.echo(bell, 3, 34, SQUARE2)
    s.pad(CHOIR, 56, 55)
    s.bass(SYNTH_BASS, 86, PUMP, 33)
    s.arp(WAVE, 40, "0.2.1.3.", 57, pan=88)
    s.stars(SQUARE1, 36, 79, pan=36, per_bar=2, seed=3)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def crystal():
    s = Song("crystal", 152, 16, "D E D Bm G A F#m Bm  G A Bm Bm G A D D")
    lead = s.melody(KEYS, 84, """F#5:4 A5:4 C#6:8 | B5:6 G#5:2 E5:8 | D5:4 F#5:4 B5:8 | D5:12 F#5:4
        | G5:4 B5:4 D6:8 | C#6:6 B5:2 A5:8 | A5:4 F#5:4 C#5:8 | D5:8 F#5:8
        | B5:3 A5:3 G5:2 D5:8 | C#5:3 E5:3 A5:2 C#6:8 | B5:12 F#5:4 | r:8 F#5:4 B5:4
        | D6:6 B5:2 G5:8 | E5:6 A5:2 C#6:8 | D6:16 | r:16""")
    s.echo(lead, 2, 38, SQUARE2)
    s.arp(HARP, 70, "0123432101234321", 62, step=1, pan=44, velocity=78, gate=.95)
    s.arp(WAVE, 34, "4...3...", 69, pan=96, gate=2)
    s.stars(SQUARE1, 38, 81, pan=24, seed=11)
    s.bass(SYNTH_BASS, 88, PUMP, 35)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def station():
    s = Song("station", 164, 16, "Cm Cm Ab Bb Cm Eb Fm G  Ab Bb Cm Cm Ab Bb G G")
    s.melody(SQUARE1, 70, """C5:3 Eb5:3 G5:2 r:2 F5:2 Eb5:4 | D5:3 Eb5:3 C5:10 | C5:3 Eb5:3 Ab5:2 r:2 G5:2 Eb5:4 | F5:3 D5:3 Bb4:10
        | G5:3 C6:3 Bb5:2 G5:8 | Eb5:3 G5:3 Bb5:2 G5:8 | Ab5:3 G5:3 F5:2 C5:8 | D5:4 G5:4 B5:8
        | C5:16 | D5:16 | Eb5:12 G5:4 | G5:16 | Ab5:8 C6:8 | Bb5:8 F5:8 | G5:16 | B5:8 r:8""", mod=4)
    s.bass(SYNTH_BASS, 100, PUMP, 36)
    s.arp(SQUARE2, 42, "0213021302130213", 60, step=1, pan=36)
    s.arp(WAVE, 34, "..3...3...3...4.", 72, step=1, pan=96)
    s.pad(CHOIR, 48, 60)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def space():
    s = Song("space", 138, 16, "Fmaj7 G Em Am Fmaj7 G C C  Am F C G Am F Dm G")
    flute = s.melody(KEYS, 80, """E5:12 C5:4 | D5:12 B4:4 | G5:8 B4:8 | C5:16
        | A4:4 C5:4 F5:4 A5:4 | G5:12 D5:4 | E5:16 | r:16
        | A5:12 E5:4 | F5:8 A5:8 | G5:12 E5:4 | D5:16
        | C5:4 E5:4 A5:8 | A5:6 G5:2 F5:8 | F5:8 D5:8 | D5:8 B4:8""", mod=8)
    s.echo(flute, 4, 32, SQUARE2)
    s.stars(SQUARE1, 40, 79, pan=96, per_bar=4, seed=5)
    s.pad(CHOIR, 60, 55)
    s.arp(HARP, 66, "01234321", 53, pan=44, velocity=76, gate=1)
    s.arp(WAVE, 32, "5...4...", 70, pan=92, gate=2)
    s.bass(SYNTH_BASS, 84, PUMP, 33)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def rest():
    s = Song("rest", 130, 16, "G D Em C G Em Am D  C D Bm Em C D G G")
    s.melody(KEYS, 82, """D5:4 G5:4 B5:6 A5:2 | A5:8 F#5:8 | G5:4 E5:4 B4:8 | C5:4 E5:4 G5:8
        | B5:6 A5:2 G5:4 D5:4 | E5:6 F#5:2 G5:8 | C6:4 B5:4 A5:4 E5:4 | F#5:16
        | E5:4 G5:4 C6:8 | B5:4 A5:4 F#5:8 | D5:4 F#5:4 B5:8 | G5:16
        | E5:6 G5:2 E5:8 | D5:4 E5:4 F#5:4 A5:4 | G5:16 | r:16""", mod=6)
    s.arp(HARP, 72, "02132132", 55, pan=48, velocity=82, gate=1)
    s.pad(CHOIR, 50, 55)
    s.bass(SYNTH_BASS, 90, PUMP, 43)
    s.arp(SQUARE2, 26, "..3...4.", 60, pan=92)
    s.stars(SQUARE1, 34, 79, pan=24, per_bar=2, seed=9)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def boss():
    s = Song("boss", 186, 18, "Dm Dm  Dm Dm Eb Dm Dm Bb Gm A  Bb C Dm Dm Eb Eb A A")
    s.melody(SQUARE_LEAD, 80, """D5:3 D5:3 F5:2 A5:6 G#5:2 | A5:4 F5:4 D5:8 | Eb5:3 Eb5:3 G5:2 Bb5:8 | A5:4 G5:2 F5:2 D5:8
        | D6:6 C6:2 A5:4 F5:4 | Bb5:6 A5:2 F5:8 | G5:4 Bb5:4 D6:8 | C#6:8 A5:8
        | F5:4 Bb5:4 D6:8 | E5:4 G5:4 C6:8 | A5:12 F5:4 | D5:2 E5:2 F5:2 G5:2 A5:8
        | Bb5:8 G5:8 | Eb5:4 G5:4 Bb5:8 | A5:4 C#6:4 E6:8 | C#6:8 A5:8""", start=2, mod=4)
    s.bass(GUITAR, 62, "1.1.1.1.1.1.1.5.", 38, pan=44)
    s.bass(SYNTH_BASS, 96, "1111811118111181", 26)
    s.arp(SQUARE2, 44, "0121012101210121", 69, step=1, pan=90)
    s.drums(96, BOSS_BEAT, BOSS_FILL)
    s.track(TIMPANI, 80)["notes"] = [(p, 3, 38 if p < 48 else 45, 100) for p in (0, 6, 12, 16, 22, 24, 28, 30)]
    s.save()


def nebula():
    s = Song("nebula", 158, 16, "Am F C G Am F E E  F G Am Am Dm F E E")
    lead = s.melody(SQUARE_LEAD, 68, """A4:4 C5:4 E5:6 D5:2 | C5:4 A4:4 F5:8 | E5:4 G5:4 C6:6 B5:2 | B5:8 G5:8
        | A5:6 G5:2 E5:4 C5:4 | F5:4 A5:4 C6:8 | B5:6 A5:2 G#5:8 | E5:12 r:4
        | F5:4 A5:4 C6:6 A5:2 | G5:4 B5:4 D6:8 | C6:6 B5:2 A5:8 | E5:4 A5:4 C6:8
        | D6:6 C6:2 A5:8 | F5:4 A5:4 C6:8 | B5:6 G#5:2 E5:8 | r:16""", mod=5)
    s.echo(lead, 3, 30, SQUARE2, pan=30)
    s.pad(CHOIR, 52, 55)
    s.arp(WAVE, 36, "0.1.2.1.", 57, pan=96, gate=1.5)
    s.stars(SQUARE1, 36, 79, pan=90, seed=21)
    s.bass(SYNTH_BASS, 94, PUMP, 33)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def comet():
    s = Song("comet", 172, 16, "Em D C D Em D C B  Am C D Em Am C B B")
    lead = s.melody(KEYS, 86, """B4:2 E5:2 G5:2 B5:4 A5:2 G5:4 | F#5:6 E5:2 D5:8 | E5:2 G5:2 C6:4 B5:4 G5:4 | A5:12 F#5:4
        | B4:2 E5:2 G5:2 B5:4 A5:2 G5:4 | F#5:4 A5:4 D6:8 | C6:4 B5:4 G5:4 E5:4 | D#5:12 r:4
        | A5:4 C6:4 E6:6 D6:2 | C6:4 G5:4 E5:8 | F#5:4 A5:4 D6:6 C6:2 | B5:12 G5:4
        | A5:4 E5:4 C6:6 B5:2 | A5:4 G5:4 E5:8 | F#5:4 D#5:4 B4:8 | r:16""", mod=6)
    s.echo(lead, 2, 34, WAVE, pan=96)
    s.arp(SQUARE2, 40, "0120120134010120", 64, step=1, pan=36)
    s.stars(SQUARE1, 34, 83, pan=80, per_bar=2, seed=33)
    s.pad(CHOIR, 46, 52)
    s.bass(SYNTH_BASS, 100, PUMP, 28)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def galaxy():
    s = Song("galaxy", 148, 16, "Dmaj7 Bm7 Gmaj7 A Dmaj7 Bm7 Em7 A  Gmaj7 A F#m Bm Gmaj7 A D D")
    lead = s.melody(GLOCK, 74, """F#5:4 A5:4 C#6:8 | B5:4 F#5:4 D5:8 | G5:4 B5:4 D6:6 C#6:2 | C#6:8 A5:8
        | F#5:2 A5:2 D6:4 C#6:4 A5:4 | B5:6 A5:2 F#5:8 | G5:4 E5:4 B5:8 | A5:12 r:4
        | B5:4 D6:4 G6:8 | E6:4 C#6:4 A5:8 | F#5:4 A5:4 C#6:8 | D6:6 C#6:2 B5:8
        | G5:4 B5:4 D6:8 | E6:6 D6:2 C#6:8 | D6:16 | r:16""")
    s.echo(lead, 3, 30, WAVE, pan=92)
    s.arp(HARP, 62, "0123432101234321", 55, step=1, pan=40, velocity=74, gate=.95)
    s.pad(CHOIR, 50, 57)
    s.arp(SQUARE2, 28, "3...2...", 69, pan=88, gate=2)
    s.stars(SQUARE1, 38, 81, pan=24, per_bar=3, seed=45)
    s.bass(SYNTH_BASS, 90, PUMP, 33)
    s.drums(96, BEAT, FILL, every4=BEAT2)
    s.save()


def boss2():
    s = Song("boss2", 188, 18, "Cm Cm  Cm Ab Bb G Cm Ab Fm G  Ab Bb Cm Cm Ab Bb G G")
    s.melody(SQUARE_LEAD, 80, """C5:2 C5:2 Eb5:2 G5:4 F5:2 Eb5:4 | Ab5:6 G5:2 Eb5:8 | F5:2 F5:2 Bb5:4 D6:4 Bb5:4 | B5:8 G5:8
        | C6:6 Bb5:2 G5:4 Eb5:4 | Ab5:4 C6:4 Eb6:8 | D6:4 C6:2 Bb5:2 F5:8 | B5:8 D6:8
        | C6:4 Ab5:4 Eb5:8 | D6:4 Bb5:4 F5:8 | G5:12 C6:4 | Eb6:8 D6:4 C6:4
        | Ab5:4 C6:4 Eb6:8 | F6:6 D6:2 Bb5:8 | B5:4 D6:4 G6:8 | G6:8 B5:8""", start=2, mod=3)
    s.bass(GUITAR, 60, "1.1.1.1.1.1.5.8.", 36, pan=84)
    s.bass(SYNTH_BASS, 96, "1111811118111151", 24)
    s.arp(SQUARE2, 42, "0120012001200121", 67, step=1, pan=40)
    s.pad(CHOIR, 50, 55, bars=range(2, 18))
    s.drums(96, BOSS_BEAT, BOSS_FILL)
    s.track(TIMPANI, 80)["notes"] = [(p, 3, 36, 100) for p in (0, 4, 8, 12, 16, 20, 24, 26, 28, 30)]
    s.save()


def legend():
    """Epic, for legendary and mythical Pokémon: horns over a choir, timpani and a pulsing string of square waves."""
    s = Song("legend", 150, 18, "Dm Dm  Dm Bb F C Dm Bb C A  Bb C Dm Dm Gm Bb A A")
    horn = s.melody(HORN, 96, """D5:6 E5:2 F5:4 A5:4 | Bb5:8 A5:4 F5:4 | C6:6 A5:2 F5:8 | G5:4 E5:4 C5:8
        | D5:4 F5:4 A5:6 G5:2 | F5:4 D5:4 Bb4:8 | C5:4 E5:4 G5:4 C6:4 | A5:12 C#5:4
        | D6:6 C6:2 Bb5:8 | C6:6 Bb5:2 G5:8 | A5:6 G5:2 F5:4 E5:4 | D5:12 A4:4
        | Bb4:4 D5:4 G5:8 | F5:6 G5:2 D6:8 | C#6:8 E6:8 | A5:16""", start=2, mod=3)
    s.echo(horn, 3, 28, SQUARE1, pan=96)
    s.pad(CHOIR, 72, 55)
    s.arp(SQUARE2, 40, "0010001000100012", 62, step=1, pan=36)
    s.arp(WAVE, 36, "4.3.2.3.", 69, pan=88, gate=2, bars=range(2, 18))
    s.bass(SYNTH_BASS, 96, "1.1.1.1.8.1.1.5.", 26, bars=range(2, 18))
    s.drums(96, EPIC_BEAT, EPIC_FILL, bars=range(2, 18))
    roll = [(p, 1.8, 38, 60 + p * 2) for p in range(0, 32, 2)]  # Grows into the first bar
    hits = [(bar * 16 + p, 3, 45 if name[0] in "ACF" else 38, 110 if p == 0 else 90)
            for bar, name in enumerate(s.chords) if bar >= 2 for p in (0, 6)]
    s.track(TIMPANI, 84)["notes"] = roll + hits
    s.save()


if __name__ == "__main__":
    for song in (title, meteor, moon, crystal, station, space, rest, boss, nebula, comet, galaxy, boss2, legend):
        song()
