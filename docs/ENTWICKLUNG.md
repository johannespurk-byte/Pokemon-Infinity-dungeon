# Entwicklung

## Wo liegt was?

| Datei | Inhalt |
| --- | --- |
| `src/infinity_dungeon.c` | Das ganze Spiel: Starterwahl, Etagen, Kampf, Items, Team, Anzeige |
| `src/infinity_intro.c` | Intro und Titelbild |
| `include/infinity_dungeon.h` | Schalter `INFINITY_DUNGEON_MODE` und gemeinsame Funktionen |
| `dev_scripts/infinity_dungeon_gfx.py` | Erzeugt alle Bilder in `graphics/infinity_dungeon/` |
| `dev_scripts/infinity_dungeon_music.py` | Erzeugt die acht Musikstücke `sound/songs/midi/mus_infinity_*.mid` |
| `sound/voicegroups/infinity_dungeon.inc` | Instrumente der Musik |

Mit dem Originalspiel verbunden ist das an zwei Stellen: `src/intro.c` startet das eigene Intro, und `src/main_menu.c` öffnet bei „NEW GAME“ die Starterwahl. Steht `INFINITY_DUNGEON_MODE` auf `FALSE`, startet wieder das normale Pokémon Emerald.

## Bauen

```bash
make -j$(nproc)
```

Es entsteht `Pokemon-Infinity-dungeon.gba`. Name und interner Titel stehen ganz oben im `Makefile` (`FILE_NAME` und `TITLE`, der Titel darf höchstens 12 Zeichen haben). Den `GAME_CODE` nicht ändern: Emulatoren erkennen daran, wie das Spiel speichert.

`make compare` schlägt immer fehl, weil die ROM nicht mehr dem Original entspricht.

## Werte anpassen

Alles steht in `src/infinity_dungeon.c`:

| Was | Wo |
| --- | --- |
| Abstand der Rastplätze, Bosse und Höhlen | `FLOORS_PER_BLOCK`, `BOSS_INTERVAL`, `FLOORS_PER_CAVE` |
| Startlevel | `START_LEVEL` |
| Ab wann und wie oft B gewählt wird | `SPECIAL_B_LEVEL`, `ATTACK_CHOICE_INTERVAL` |
| Level und Stärke von A | `sLevelsA`, `sPowersA`, `sMaxMovePowersA` |
| Ladezeit und Stärke der Wirkungen von B | `sPatterns` |
| Welche Attacke welche Wirkung hat | `sAttackPatterns`, sonst `GetAttackPattern` |
| Lauftempo | `CalcPlayerSpeed`, `CalcEnemySpeed` |
| Anzahl und Level der Gegner | `SpawnEnemies` |
| Horden, Totems, Megas und Legendäre | `SpawnSpecials`, `sEnemyKinds` |
| Wie starke Arten auf welcher Etage vorkommen | `sEnemyStatTotals` |
| Bosse | `sBossSpecies` |
| Inhalt der Truhen | `sChestItems` |
| Auswahl der Starter | `GenerateStarters` |
| Reihenfolge der Höhlen und ihre Musik | `sCaveThemes`, `sThemeSongs` |

Zeiten werden in Bildern gezählt, 60 sind etwa eine Sekunde.

`MAX_ENEMIES` darf höchstens 32 sein (wegen `hitMask`). `FLOORS_PER_CAVE` muss ein Vielfaches von `FLOORS_PER_BLOCK` sein.

## Grafik und Musik ändern

Die Skripte überschreiben ihre Ausgabedateien. Ändere deshalb das Skript und nicht nur das Bild oder die MIDI-Datei. Das Grafik-Skript braucht Python mit Pillow.

```bash
python3 dev_scripts/infinity_dungeon_gfx.py
python3 dev_scripts/infinity_dungeon_music.py
make -j$(nproc)
```

Ein neues Musikstück muss außerdem hier eingetragen werden: `sound/song_table.inc`, `include/constants/songs.h`, `sound/songs/midi/midi.cfg` und `ld_script.ld`. Die vorhandenen Einträge `mus_infinity_*` dienen als Vorlage.

## Worauf man achten muss

- **Compiler:** Der Code wird mit `agbcc` (C89) übersetzt. Variablen müssen am Anfang eines Blocks stehen, und Warnungen brechen den Bau ab.
- **Speicher:** EWRAM ist zu etwa 95 % und IWRAM zu etwa 94 % belegt. Größere Daten gehören in den Heap (`struct Dungeon`) oder ins ROM.
- **Tempo:** Die Leisten werden getrennt vom Rest der Anzeige neu gezeichnet (`redrawBars`). Wird jedes Mal alles gezeichnet, ruckelt das Spiel.
- **Sprites:** Gegner haben nur in der Nähe des Bildschirms ein Sprite, weil es weniger Sprites als Gegner geben kann.

## Check auf GitHub

Der Check in `.github/workflows/build.yml` baut die ROM. Er startet nur von Hand: auf GitHub unter **Actions → CI → Run workflow**.

## Noch offen

- Spielstand und dauerhafter Rekord
- Deutsche Namen für Pokémon und Attacken, deutsches Hauptmenü
- Schwierigkeit in den hohen Etagen ausgiebig testen
