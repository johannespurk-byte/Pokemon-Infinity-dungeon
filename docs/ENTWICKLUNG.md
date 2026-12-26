# Entwicklung

Diese Seite erklärt, wie das Spiel aufgebaut ist, wie du es baust und wo du Werte, Pokémon, Grafik und Musik änderst.

## Inhalt

- **[1. Überblick](#1-überblick)**
  - [Wo liegt was?](#wo-liegt-was)
  - [Verbindung zum Originalspiel](#verbindung-zum-originalspiel)
  - [Bauen](#bauen)
  - [Check auf GitHub](#check-auf-github)
  - [Grenzen](#grenzen)
- **[2. Werte anpassen](#2-werte-anpassen)**
  - [Etagen und Höhlen](#etagen-und-höhlen)
  - [Spieler und Attacken](#spieler-und-attacken)
  - [Gegner](#gegner)
  - [Bosse](#bosse)
  - [Items, Mega, Tera und Fusion](#items-mega-tera-und-fusion)
  - [Starter und Pokédex](#starter-und-pokédex)
  - [Challenges, Zeitmodi und Rekorde](#challenges-zeitmodi-und-rekorde)
  - [Musik und Titelbild](#musik-und-titelbild)
  - [Sternenstaub und Preise](#sternenstaub-und-preise)
- **[3. Pokémon](#3-pokémon)**
  - [Nummern und Daten](#nummern-und-daten)
  - [Welche Bilder wo benutzt werden](#welche-bilder-wo-benutzt-werden)
  - [Große Bilder](#große-bilder)
  - [Laufbilder des Spielers](#laufbilder-des-spielers)
  - [Laufbilder der anderen](#laufbilder-der-anderen)
  - [Shinys](#shinys)
  - [Pokémon des Spielers und Level](#pokémon-des-spielers-und-level)
  - [Fusionen](#fusionen)
  - [Mega und Tera](#mega-und-tera)
- **[4. Spielstand](#4-spielstand)**
  - [Aufbau](#aufbau)
  - [Regeln beim Erweitern](#regeln-beim-erweitern)
- **[5. Grafik, Musik und Höhlen](#5-grafik-musik-und-höhlen)**
  - [Skripte starten](#skripte-starten)
  - [Neue Höhle hinzufügen](#neue-höhle-hinzufügen)
  - [Wetter](#wetter)
  - [Klang der Musik](#klang-der-musik)
  - [Neues Musikstück hinzufügen](#neues-musikstück-hinzufügen)
- **[6. Tempo](#6-tempo)**
  - [Budget und Messen](#budget-und-messen)
  - [Anzeige und Text](#anzeige-und-text)
  - [Sprites](#sprites)
  - [Gegner und Bewegung](#gegner-und-bewegung)
  - [Karte und Beute](#karte-und-beute)
- **[7. Noch offen](#7-noch-offen)**

## 1. Überblick

### Wo liegt was?

| Datei | Inhalt |
| --- | --- |
| `src/infinity_dungeon.c` | Das ganze Spiel: Hauptmenü, Starterwahl, Challenge, Pokédex, Erfolge, Rekorde, Optionen, Etagen, Kampf, Items, Team, Anzeige |
| `src/infinity_mons.c`, `include/infinity_mons.h` | Zugriff auf die Pokémon: Werte, Icons, Rufe, Typentabelle |
| `src/data/infinity_mons/`, `include/constants/infinity_mons.h`, `sound/infinity_cries.inc` | Erzeugte Daten aller Pokémon und Attacken. Nicht von Hand ändern |
| `dev_scripts/infinity_dungeon_mons.py` | Erzeugt diese Daten aus einem anderen Projekt |
| `dev_scripts/infinity_dungeon_fronts.py` | Übernimmt die großen Bilder und die Laufbilder der Pokémon aus einem anderen Projekt |
| `dev_scripts/infinity_dungeon_actors.py` | Rechnet die Laufbilder für Gegner und Helfer auf sechs gemeinsame Paletten um |
| `dev_scripts/infinity_dungeon_names_de.txt` | Deutsche Namen der Pokémon und Attacken, die das Skript einsetzt |
| `src/infinity_intro.c` | Intro und Titelbild |
| `include/infinity_dungeon.h` | Schalter `INFINITY_DUNGEON_MODE` und gemeinsame Funktionen |
| `dev_scripts/infinity_dungeon_gfx.py` | Erzeugt alle Bilder in `graphics/infinity_dungeon/` |
| `dev_scripts/infinity_dungeon_music.py` | Erzeugt die dreizehn Musikstücke `sound/songs/midi/mus_infinity_*.mid` |
| `sound/voicegroups/infinity_dungeon.inc` | Instrumente der Musik |

### Verbindung zum Originalspiel

- `src/intro.c` startet das eigene Intro.
- `src/sound.c` und `src/pokemon_icon.c` haben je eine zusätzliche Funktion für die neuen Pokémon.
- `src/sprite.c`, `src/text.c` und `src/blit.c` sind schneller gemacht, siehe [Tempo](#6-tempo).
- Das originale Hauptmenü in `src/main_menu.c` und das Optionsmenü werden nicht mehr benutzt.

Steht `INFINITY_DUNGEON_MODE` auf `FALSE`, startet wieder das normale Pokémon Emerald.

### Bauen

```bash
make -j$(nproc)
```

Es entsteht `Pokemon-Infinity-dungeon.gba`.

- **Name und Titel:** Sie stehen ganz oben im `Makefile` (`FILE_NAME` und `TITLE`, der Titel darf höchstens 12 Zeichen haben).
- **`GAME_CODE` nicht ändern:** Emulatoren erkennen daran, wie das Spiel speichert.
- **`make compare` schlägt immer fehl**, weil die ROM nicht mehr dem Original entspricht.

### Check auf GitHub

Der Check in `.github/workflows/build.yml` baut die ROM. Er startet nur von Hand: auf GitHub unter **Actions → CI → Run workflow**.

### Grenzen

- **ROM:** etwa 87 % von 32 MB sind belegt. Davon entfallen rund 6 MB auf die neuen Rufe, 1,7 MB auf die großen Bilder, 1,2 MB auf die Laufbilder des Spielers und 3,5 MB auf die der anderen.
- **Speicher:** EWRAM ist zu etwa 95 % und IWRAM zu etwa 94 % belegt. Größere Daten gehören in den Heap (`struct Dungeon`) oder ins ROM.
- **Compiler:** Der Code wird mit `agbcc` (C89) übersetzt. Variablen müssen am Anfang eines Blocks stehen, und Warnungen brechen den Bau ab.
- **Gegner:** `MAX_ENEMIES` darf höchstens 32 sein (wegen `hitMask`).
- **Höhlen:** `FLOORS_PER_CAVE` muss ein Vielfaches von `FLOORS_PER_BLOCK` sein.

## 2. Werte anpassen

Alles steht in `src/infinity_dungeon.c`. Zeiten werden in Bildern gezählt, 60 sind etwa eine Sekunde.

### Etagen und Höhlen

| Was | Wo |
| --- | --- |
| Abstand der Rastplätze, Bosse und Höhlen | `FLOORS_PER_BLOCK`, `BOSS_INTERVAL`, `FLOORS_PER_CAVE` |
| Länge des Normalmodus, Belohnung beim Sieg | `NORMAL_MODE_FLOORS`, `VICTORY_STARDUST` |
| Schwierigkeit des kürzeren Normalmodus | `GetDepth` mit `NORMAL_MODE_SCALE` und `NORMAL_MODE_EASY`: Etage 50 ist so schwer wie Etage 100 im Endlosmodus |
| Speicherpunkte im Endlosmodus | `CHECKPOINT_FLOORS`, `IsCheckpoint` |
| Aufbau der Etagen | `GenerateFloor` und die Funktionen davor |
| Reihenfolge der Höhlen | `GetCaveTheme`, `sCaveSteps` |
| Musik, Typen und Formen einer Höhle | `sThemeSongs`, `sThemeTypes`, `sThemeLayouts` |
| Wetter einer Höhle | `sThemeWeathers`, `SetUpWeather`, `UpdateWeather` |
| Farben der Minikarte | `MAP_COLOR_FLOOR` und die Werte daneben |

### Spieler und Attacken

| Was | Wo |
| --- | --- |
| Startlevel | `START_LEVEL` |
| Höchstes Level des Spielers | `PLAYER_MAX_LEVEL`, `GetMaxLevel` |
| Lauftempo | `CalcPlayerSpeed`, `CalcEnemySpeed`, `PLAYER_SPEED_PERCENT` (Spieler +15 %), `GAME_SPEED_PERCENT` (alle Läufer und Schüsse +10 %, Schüsse fliegen gleich weit) |
| Ab wann und wie oft B gewählt wird | `SPECIAL_B_LEVEL`, `ATTACK_CHOICE_INTERVAL` |
| Level und Stärke von A | `sLevelsA`, `sPowersA`, `sMaxMovePowersA` |
| Ladezeit und Stärke der Wirkungen von B | `sPatterns` |
| Welche Attacke welche Wirkung hat | `sAttackPatterns`, sonst `GetAttackPattern` |
| Fähigkeit des Spielers (+30 % bei wenig KP) | `GetPinchAbilityName`, `IsInPinch`, `PINCH_PERCENT` in `HurtEnemy` |
| Statuseffekte: Chance, Dauer, Schaden | `sStatuses` |
| Erfahrung pro Gegner (zurzeit 50 %) | `EXP_PERCENT` in `DropExpOrbs` |
| Rollen der Begleiter | `sTypeRoles`, `sRoles`, `HEAL_INTERVAL` |

### Gegner

| Was | Wo |
| --- | --- |
| Anzahl und Level der Gegner | `SpawnEnemies` |
| Horden, Totems, Megas und Legendäre, Häufigkeit und Stufe der Shinys | `SpawnSpecials`, `sEnemyKinds` |
| Fusionen als Gegner | `FUSED_ENEMY_FLOOR`, `SpawnFusion`, Chance in `SpawnSpecials` |
| Wie oft Gegner angreifen | `shootTimer` und `attackTimer` in den Funktionen der Gegner |
| Wie die Gegner im Endlosmodus weiter wachsen | `ENDLESS_FLOOR`, `ENDLESS_LEVELS`, `ENDLESS_PERCENT`, `GetFloorLevel`, `GetEnemyEndlessPercent` |
| Wie starke Arten auf welcher Etage vorkommen | `sEnemyStatTotals` |
| Stärke der Schwierigkeitsstufen | `sEnemyHpFactors`, `sEnemyAttackFactors` |

### Bosse

| Was | Wo |
| --- | --- |
| Bosse, ihre drei Angriffe (der dritte ab der zweiten Leiste) und ihre Fähigkeit | `sBosses` |
| Ablauf der Boss-Angriffe | `UpdateBossAttack`, Pause dazwischen in `UpdateBoss` |
| Fähigkeiten der Bosse: Name, Text, Wirkung | `sBossAbilities`, abgefragt mit `HasBossEffect` und `IsBossEffectActive`; Schaden in `ApplyBossDefense` |
| Boss Rush | `RUSH_START_LEVEL` und die Werte daneben, `ShuffleBosses`, `OfferRushHelpers`, abgefragt mit `sBossRush` |

### Items, Mega, Tera und Fusion

| Was | Wo |
| --- | --- |
| Inhalt der Truhen | `sChestItems`, `OpenChest` |
| Fallen in Truhen | `sTrapChances`, `SpringTrap` |
| Preis und Höchstzahl der DNA-Keile | `SPLICER_PRICE`, `MAX_SPLICERS`, Chance in `OpenChest` |
| Level für Mega und Tera | `MEGA_LEVEL`, `TERA_LEVEL`, für die Tages-Challenge mit `_DAILY` |
| Farben der Tera-Typen | `sTeraColors` |
| Tera in der Pause aus- und einschalten | `ToggleTera`, `teraOff` in `struct RunExtra` |
| Fusion trennen | `SplitFusion`, `DrawSplitPreview` |
| Neue Attacken nach Fusion und Trennen | `ReassignAttacks` |

### Starter und Pokédex

| Was | Wo |
| --- | --- |
| Auswahl der Starter | `GenerateStarters`, `sStarterStatTotals` |
| Gefangene Shinys und Freigeschaltete als zufällige Starter | `AddSpecialStarter`, `SPECIAL_STARTER_CHANCE` (jeweils 1 zu 4 je Typ) |
| Preis der Starter im Pokédex | `GetDexPrice`, gekaufte stehen in `sSave.unlocked` (`IsUnlocked`) |
| Endentwicklung wählen (SELECT) | `HasSeveralFinalForms`, `GetFinalForm`, `ChangeFinalForm`, `PrintFinalForm` |
| Was Glück bewirkt | `GetLuck` und alle Stellen, die es benutzen |

### Challenges, Zeitmodi und Rekorde

| Was | Wo |
| --- | --- |
| Tages-Challenge: Ziele, Belohnung, Bedingungen | `sDailyGoals`, `sDailyStardust`, `sConditions` |
| Welcher Tag welche Regeln hat | `SetUpDailyChallenge` |
| Was eine Bedingung bewirkt | alle Stellen mit `HasCondition` |
| Regeln der Challenge | `IsAllowedStarter`, `sMonoTypeLimits` |
| Stoppuhr und Countdown | `STOPWATCH_FLOORS`, `STOPWATCH_STARDUST`, `COUNTDOWN_START` und folgende, `GetFloorTime`, `UpdateClock` |
| Rekorde der Modi mit Zeit | `GetRecordMode`, `UpdateBestFloor`, `UpdateBestTime`, `DrawRecordModes` |
| Erfolge | `sAchievements`, ausgelöst mit `UnlockAchievement` |

### Musik und Titelbild

| Was | Wo |
| --- | --- |
| Musik der Etagen und Bosse | `sFloorSongs`, `GetFloorSong`, `GetBossSong` |
| Epische Musik bei legendären Pokémon | `UpdateLegendSong`, `IsLegendEnemy` |
| Name und Jahr im Titelbild | `sText_Copyright` in `src/infinity_intro.c` |

### Sternenstaub und Preise

- **Einnahmen:** `GainStardust` rechnet (10 + Tiefe) × (5 + Sammler-Stufe) ÷ `STARDUST_DIVISOR` (75), mal dem Faktor der Art und dem Glück. Der Rest zählt als Chance auf einen Staub mehr.
- **Laden:** Die Preise kommen aus `GetShopPrice`. Was am Rastplatz gekauft wird, trägt `BuyOffer` auch in den gespeicherten Versuch ein.
- **Sternenshop:** Preis und Stufen stehen in `sUpgrades`.

## 3. Pokémon

### Nummern und Daten

Das Spiel benutzt eigene Nummern (`MON_...` und `ATTACK_...`) und eigene Tabellen. Die Originaltabellen von Emerald kennen nur die Pokémon bis Hoenn und bleiben unverändert. Bis 1025 entsprechen die Nummern dem Nationalen Pokédex, danach folgen die Regionalformen.

Die Daten werden aus der fertig gebauten ROM von Pokémon Gangster Outbreak gelesen, die Bilder aus dessen Quelldateien. Das Projekt wird dabei nicht verändert. So übernimmst du dort geänderte Werte und Bilder:

```bash
python3 dev_scripts/infinity_dungeon_mons.py "/pfad/zu/Pokemon Gangster Outbreak"
python3 dev_scripts/infinity_dungeon_fronts.py "/pfad/zu/Pokemon Gangster Outbreak"
python3 dev_scripts/infinity_dungeon_actors.py
make -j$(nproc)
```

- **Fehlende Entwicklungen** stehen in `EXTRA_EVOLUTIONS` im ersten Skript: Ninjatom als zweite Endform von Nincada (Level 20) und Salmagnis als Entwicklung von Barschuft (Level 32).
- **Positionen der Werte** stehen oben im ersten Skript und passen zur pokeemerald-expansion 1.17.2. Bei einer anderen Version müssen sie vielleicht angepasst werden.
- **Deutsche Namen** stehen in `dev_scripts/infinity_dungeon_names_de.txt`, je Zeile `Englisch=Deutsch`. Ein Pokémon-Name darf höchstens 12 Zeichen haben, eine Attacke 16. Nach einer Änderung muss das erste Skript neu laufen.

### Welche Bilder wo benutzt werden

| Bilder | Tabellen | Wo |
| --- | --- | --- |
| Große Bilder, 64x64 | `sMonFronts`, `sMegaFronts` | Starterwahl, Pokédex, Pause, Boss-Ankündigung |
| Laufbilder mit eigenen Farben | `sMonWalks`, `sMegaWalks` | Pokémon des Spielers im Dungeon |
| Laufbilder mit gemeinsamen Farben | `sActors`, `sMegaActors` | Gegner, Bosse, Helfer und Gefangene im Dungeon |
| Icons | wie im Original | Menüs, und wo Laufbilder fehlen |

### Große Bilder

- **Laden:** Die Bilder haben zwei Animationsbilder und liegen gepackt im ROM. `LoadInfinityMonFront` lädt immer nur eins, bei Shinys mit den Farben ihrer Stufe. `MakeInfinityFront` rechnet auch die Farben von Fusionen aus.
- **Starterwahl und Pokédex:** `ShowFront` zeigt das Pokémon unter dem Cursor, im Pokédex als Schatten, wenn es noch nicht entdeckt ist.
- **Pause:** `CreatePauseFront` leiht sich eine Palette, die gerade kein Sprite benutzt, und gibt sie in `DestroyPausePicture` zurück. Fehlt der Platz dafür, zeigt sie das vergrößerte Bild aus dem Dungeon.
- **Boss-Ankündigung** (`PHASE_BOSS_INTRO`): `DrawBossIntro` zeichnet den Text, `StartBossIntro` lässt das Bild auf doppelte Größe wachsen, und nach `BOSS_INTRO_FRAMES` Bildern oder einem Tastendruck geht es los. Pause und Ankündigung benutzen beide `CreateDungeonFront`.

### Laufbilder des Spielers

- **Aufbau:** je zwei Bilder für unten, oben und links, bei `WALK_RIGHT` auch für rechts, sonst wird links gespiegelt. `WALK_BIG` sind große Legendäre mit 64x64.
- **Ablauf:** `CreatePlayerWalk` entpackt sie in den Heap (`walkPics`), `UpdatePlayerWalk` kopiert das passende Bild ins VRAM.
- **Ohne Laufbilder:** Pokusan und einige Mega-Formen haben keine, dann bleibt es beim Icon (`CreatePlayerIcon`).
- **Palette:** Jedes Laufbild hat eigene Farben und braucht die letzte freie Palette (`TAG_SHINY`), für Gegner und Helfer reicht es nicht. Das seltene Portal nimmt dann die Palette einer Aura, die niemand auf der Etage hat (`FindSpareAura`).

### Laufbilder der anderen

- **Farben:** Alle teilen sich sechs Paletten, die `infinity_dungeon_actors.py` passend zu allen Laufbildern berechnet (braucht numpy). `LoadInfinityActorPalettes` ersetzt damit auf jeder Etage die Paletten der Icons, deshalb darf dort kein normales Icon mit diesen Paletten stehen.
- **Größe:** Große Legendäre sind auf 32x32 verkleinert. Wer keine Laufbilder hat, bekommt sein Icon mit den neuen Farben (`ACTOR_ICON`).
- **Sprites:** Darum kümmern sich `CreateInfinityActor` und `UpdateInfinityActor`, um Shinys und Fusionen `LoadInfinityActorColors`. Bosse und andere vergrößerte Gegner werden über ihre zweite Affine-Animation gespiegelt.

### Shinys

Schillernde Pokémon haben keine eigenen Bilder: `LoadInfinityShinyPalette` rechnet die Farben ihrer Palette um, für jede Stufe anders. Mehr als 16 Sprite-Paletten gibt es nicht, deshalb benutzt ein schillernder Gegner die Palette der Totem-Aura. Beide kommen nie auf derselben Etage vor.

### Pokémon des Spielers und Level

- **Zugriff:** Das Pokémon des Spielers steht in `gInfinityPlayerMon`, ob verschmolzen oder nicht. Funktionen, die eine Nummer erwarten, bekommen dafür `MON_PLAYER` und lesen die Werte mit `GetInfinityMon`.
- **Nach Änderungen** an `sRun.species` oder `sRunExtra.fusion` muss `UpdatePlayerMon` laufen, im Dungeon am besten über `RenewPlayerSprite`.
- **Level:** Es passt nicht mehr in das eine Byte von `struct Run`. Der Rest steht in `levelHigh` in `struct RunExtra2`, deshalb immer `GetLevel` und `SetLevel` benutzen. `TECHNICAL_MAX_LEVEL` (5000) verhindert nur Überläufe.
- **KP** passen höchstens bis `MAX_HP` in 16 Bit. Was ein Gegner darüber hinaus hätte, verringert über `toughness` seinen Schaden.
- **Kleinster Schaden** eines Treffers ist `MIN_DAMAGE` (2).

### Fusionen

- **Mischen:** `FuseInfinityMons` mischt Werte, Typen und Namen, `LoadInfinityFusionPalette` die Farben. Der erste Typ kommt vom Hauptteil (Form), der zweite vom Partner (Farbe).
- **Attacken:** `ReassignAttacks` sucht Schuss und Attacke A deshalb zuerst beim Hauptteil, `OpenAttackMenu` bietet für B eine Attacke vom Typ des Partners (`sPlayerTypes[1]`) an.
- **Als Gegner** (`KIND_FUSION`): Sie steht genauso in `gInfinityFusedEnemy`. `species` ist ihr Hauptteil, `fusionPartner` in `struct Dungeon` der andere. `GetEnemyMon` gibt für sie `MON_FUSED_ENEMY` zurück.
- **Nur eine je Etage:** Eine Fusion benutzt die Palette `TAG_SHINY_ENEMY`, deshalb kommt sie nie zusammen mit einem schillernden oder Totem-Pokémon vor.

So entstehen die Farben (`MakeInfinityFusionColors`, `sFusionColors`):

1. `FindColorGroups` fasst bei beiden Pokémon die Farben mit ähnlichem Farbton zu Gruppen zusammen und sortiert sie nach Fläche. Farben mit Farbton zählen dreifach.
2. Umrandungen und Gruppen unter einem Zwölftel der Fläche (Augen und andere Kleinigkeiten) bleiben, wie sie sind.
3. Die bis zu drei größten Gruppen (`FUSION_GROUPS`) des Hauptteils bekommen der Reihe nach den Farbton der größten Gruppen des Partners, mit `TintColor` bei gleicher Helligkeit. Hat der Partner weniger Gruppen, fängt er wieder vorne an.

### Mega und Tera

- **Werte:** Die der Mega-Formen stehen in `sMegas`, die Datei erzeugt `infinity_dungeon_mons.py`. Gibt es mehrere, zählt die erste.
- **Verwandlung:** `TryTransform` prüft, ob es so weit ist. `FusePlayerMon` mischt Mega-Form und Fusion, danach setzt `UpdatePlayerMon` den Tera-Typ. `sPlayerTypes` behält die Typen davor.
- **Attacken:** `GetPlayerAttackType` gibt Attacke A den Tera-Typ oder nach einer Fusion `sPlayerTypes[0]`.
- **Tera-Stücke:** `OpenPause` merkt sich den Tera-Typ in `pauseTeraType`, `ClosePause` verbraucht das alte Stück, wenn der Typ ein anderer ist.
- **Paradox-Pokémon** tragen `MON_FLAG_PARADOX`.

## 4. Spielstand

### Aufbau

`struct SaveData` liegt im Speichersektor, den das Originalspiel für aufgezeichnete Kämpfe benutzt. Ein `STATIC_ASSERT` prüft, dass sie hineinpasst.

| Teil | Inhalt |
| --- | --- |
| `struct Run` | Der Versuch vom letzten Rastplatz (`SaveRun`) |
| `struct RunExtra` | Fusion, Mega, Tera und Tages-Challenge des Versuchs. Mega, Tera und `fusionMain` benutzen freie Bits |
| `struct RunExtra2` | Tera-Stücke als Bitmaske über `sKits`, Megasteine der Helfer, der Rest des Levels |
| `dailyRun`, `dailyExtra`, `dailyExtra2` | Eigener Speicherplatz der Tages-Challenge |
| `unlocked` | Ein Bit je Pokémon, das im Pokédex gekauft wurde |
| `bestTimes`, `stopwatchBest`, `countdownBest`, `rushBest` | Rekorde der Zeitmodi und des Boss Rush |
| `recordTimes` | Zeiten der Rekorde in Bildern, mit `RECORD_WON` nach einem Sieg |
| `runTime`, `dailyTime` | Zeiten der gespeicherten Versuche |

Dazu kommen Rekorde nach Etage, Optionen, Sternenstaub, Verbesserungen, Pokédex und Erfolge.

### Regeln beim Erweitern

1. **Neue Felder nur am Ende von `struct SaveData`.** Sie sind in alten Spielständen 0 und brauchen keine neue Version.
2. **`struct Run`, `struct RunExtra` und `struct RunExtra2` nicht vergrößern**, denn dahinter stehen andere Daten.
3. **Jede andere Änderung braucht eine höhere `SAVE_VERSION`.** Alte Spielstände gehen dann verloren.
4. **Neue Erfolge** gehören ans Ende der Liste, **neue Optionen** hinter `OPTION_MAP`.

`MigrateTeraShards` übernimmt beim Fortsetzen alter Spielstände den einen Tera-Typ. Das Datum der Tages-Challenge kommt aus der Echtzeituhr des Moduls (`ReadDailyDay`).

## 5. Grafik, Musik und Höhlen

### Skripte starten

Die Skripte überschreiben ihre Ausgabedateien. Ändere deshalb das Skript und nicht nur das Bild oder die MIDI-Datei. Das Grafik-Skript braucht Python mit Pillow.

```bash
python3 dev_scripts/infinity_dungeon_gfx.py
python3 dev_scripts/infinity_dungeon_music.py
make -j$(nproc)
```

### Neue Höhle hinzufügen

1. In `dev_scripts/infinity_dungeon_gfx.py` die Farben bei `THEMES` und `SPACE` eintragen und die Verzierungen in `cave_tiles` zeichnen. Dann das Skript starten.
2. In `src/infinity_dungeon.c` einen Wert vor `THEME_COUNT` ergänzen und alle Tabellen mit `[THEME_COUNT]` erweitern.
3. `sCaveSteps` anpassen: Keine der Zahlen darf mit `THEME_COUNT` einen gemeinsamen Teiler haben, sonst wiederholen sich Höhlen zu früh.

### Wetter

Das Wetter liegt auf BG3 (Priorität 1: über dem Boden, unter den Pokémon).

- **Teilchen:** `SetUpWeather` zeichnet beim Laden einer Etage 16 Kacheln mit je einem Teilchen (`WEATHER_TILE` in `CHARBASE_WEATHER`, hinter den Kacheln des Weltraums) und verteilt sie zufällig auf die Karte `MAPBASE_WEATHER`.
- **Nebel** benutzt stattdessen vier Dichten mit Bayer-Raster (`sFogPattern`), die über die Karte weich ineinander übergehen.
- **Eigener Zufall** (`NextWeatherRandom`): So bleiben die Etagen, auch die der Tages-Challenge, gleich.
- **Bewegung:** `UpdateWeather` verschiebt die Ebene jedes Bild mit der Kamera, lässt sie treiben und schwanken (`speedX`, `speedY`, `sway`) und tauscht bei `twinkle` die Farben durch.
- **Kosten:** Die Hardware mischt die Ebene halb durchsichtig (`BLDCNT_TGT1_BG3`), das kostet fast keine Rechenzeit.

### Klang der Musik

Die Musik soll nach Weltraum klingen: Synthesizer, Chor, langsames Vibrato (`mod`) auf der Melodie und viel Hall (`-R80` in `midi.cfg`).

| Baustein im Skript | Wirkung |
| --- | --- |
| `BEAT`, `BEAT2` | Techno-Beat der Etagen mit Kick auf jedem Schlag, bei `BEAT2` doppelte Kick in jedem 4. Takt |
| `FILL` | Snare-Wirbel in jedem 8. Takt |
| `ROLL` | Rollender Bass |
| `BOSS_BEAT`, `BOSS_FILL` | Beats der Bosse |
| `EPIC_BEAT`, `EPIC_FILL` | Halber Takt im epischen Stück `legend` mit Hörnern, Chor und Pauken |
| `FASTER` | Macht alle Tempi 1,07-mal so schnell |
| `stars` | Funkelnde Sterne auf den Rechteck-Kanälen |

Mehr als 5 Sample-Instrumente gleichzeitig spielt das Spiel nicht, deshalb laufen Sterne, Echos und Arpeggios auf `SQUARE1`, `SQUARE2` und `WAVE`.

### Neues Musikstück hinzufügen

Trage es hier ein. Die vorhandenen Einträge `mus_infinity_*` dienen als Vorlage:

1. `sound/song_table.inc`
2. `include/constants/songs.h`
3. `sound/songs/midi/midi.cfg`
4. `ld_script.ld`

## 6. Tempo

Das Spiel soll auch mit 30 Gegnern flüssig bleiben. Diese Regeln und Tricks sorgen dafür.

### Budget und Messen

- **Messen:** Mit Timer 3 (Vorteiler 64) hat ein Bild 4389 Takte. Wird dieses Budget überschritten, fällt ein ganzes Bild aus.
- **Budget:** Der VBlank-Interrupt braucht etwa ein Viertel jedes Bildes, davon der Musik-Mischer (`m4aSoundMain`) etwa 15 %. Für das Spiel bleiben etwa 3340 der 4389 Takte. Mit 30 Gegnern auf einem Haufen braucht ein Bild etwa 2700.

### Anzeige und Text

- **Leisten:** Sie werden getrennt vom Rest der Anzeige neu gezeichnet (`redrawBars`). Wird jedes Mal alles gezeichnet, ruckelt das Spiel.
- **Nur Teile zeichnen:** `redrawTop` und `redrawBottom` sind Bitmasken (`REDRAW_ALL`, `REDRAW_HP`, `REDRAW_LEFT`, `REDRAW_MIDDLE`, `REDRAW_RIGHT`). Bei einem Treffer, einem besiegten Gegner oder einer Abklingzeit wird nur der betroffene Teil neu gezeichnet (`RestoreHudTiles` und `RedrawHud`), höchstens einer pro Bild.
- **Warten:** Ist das Bild schon spät dran (`IsFrameLate`: nach Zeile `HUD_LAST_LINE` oder schon ein VBlank vorbei), warten die Leisten auf das nächste Bild, höchstens `HUD_MAX_WAIT` Bilder lang.
- **Banner:** `ShowBanner` merkt sich nur die beiden Zeilen (`bannerLines`). `DrawBannerStep` zeichnet sie in den nächsten zwei Bildern, eine Zeile pro Bild, über `RedrawHud`. Die ganze untere Leiste (`REDRAW_ALL`) wird in drei Bildern gezeichnet, ein Teil pro Bild. Jeder Teil stellt seine eigenen Kacheln wieder her, deshalb flackert nichts.
- **Text:** `GLYPH_COPY` in `src/text.c` kopiert einen Buchstaben zeilenweise, 8 Bildpunkte auf einmal, statt jeden Bildpunkt einzeln. Bildpunkte mit Farbe 0 bleiben durchsichtig. Das Ergebnis ist bildpunktgenau dasselbe wie vorher, aber ein Hinweis-Banner (`ShowBanner`) braucht jetzt nur noch einen Bruchteil eines Bildes statt mehr als ein ganzes. Das hilft auch in allen Menüs.
- **Balken:** `FillBitmapRect4Bit` in `src/blit.c` füllt eine Kachelzeile mit einer Maske auf einmal statt Bildpunkt für Bildpunkt. Das macht EXP-, KP- und Abklingbalken und das Löschen von Textstellen schneller.

### Sprites

- **Sprites:** Gegner haben nur in der Nähe des Bildschirms ein Sprite, weil es weniger Sprites als Gegner geben kann. `CreateEnemySprite` lässt `ENEMY_SPRITE_RESERVE` Sprites für Schüsse und Zahlen frei. Klappt ein Sprite nicht, wartet `spriteRetryTimer` eine Weile, denn ein Fehlversuch in jedem Bild kostete bei 30 Gegnern mehrere Bilder Zeit. Die Gegner-Bilder wechseln ihr Animationsbild versetzt. Pro Bild entstehen höchstens `ENEMY_SPRITES_PER_FRAME` (2) neue Gegner-Sprites, denn eines kostet etwa ein Achtel eines Bildes. Kommen viele Gegner gleichzeitig ins Bild, erscheinen sie über ein paar Bilder verteilt.
- **Sprites sortieren:** `SortSprites` in `src/sprite.c` berechnet den Sortierschlüssel jedes Sprites nur einmal pro Bild. Die Reihenfolge ist dieselbe wie im Original, aber bei vielen Sprites deutlich schneller. Dieselbe Schleife setzt auch die OAM-Koordinaten und Prioritäten. `BuildOamBuffer` ruft `UpdateOamCoords` und `BuildSpritePriorities` deshalb nicht mehr auf, das spart zwei Durchläufe über alle 64 Sprites. `AddSpritesToOamBuffer` kopiert Sprites ohne Subsprites direkt als zwei Wörter.
- **Sprites animieren:** `AnimateSprites` ruft `SpriteCallbackDummy` nicht auf. Die Affine-Funktionen laufen nur für Affine-Sprites, für alle anderen tun sie nichts. Für die Dummy-Animation setzt es nur die drei Felder zurück, die `BeginAnim` dort ändern würde. Angehaltene Animationen (`animPaused`) überspringt es ganz. Vorher setzte `ContinueAnim` dabei die Spiegel-Bits des Animationsbilds neu und machte so die Blickrichtung (`SetSpriteFacing`) der Pokémon-Symbole in den meisten Bildern rückgängig. Das Pokémon schaute deshalb fast immer nach links. Jetzt stimmt die Blickrichtung in jedem Bild.
- **Freie Sprites:** Findet `CreateSpriteIfFree` keinen freien Sprite, setzt es `noFreeSprite`, und Lebensbalken und Status-Symbole suchen erst im nächsten Bild wieder. Vorher ging bei vollen Sprites jeder getroffene Gegner in jedem Bild alle 64 Sprites durch.

### Gegner und Bewegung

- **Gedränge:** Höchstens `CROWD_LIMIT` (12) Gegner kommen näher als `CROWD_RANGE` (80 Pixel). Die übrigen überspringen ihr Update fast ganz (`CountCrowd`, `UpdateEnemy`). 30 Gegner rund um den Spieler liefen anfangs mit 20 Bildern pro Sekunde, jetzt mit etwa 57.
- **Gegner-Update:** Gegner weiter als `FAR_RANGE` (160 Pixel, außerhalb des Bildschirms) bewegen sich nur jedes zweite Bild, dafür doppelt so weit. Die Laufrichtung (`Enemy.angle`) wird nur jedes zweite Bild berechnet. `CanStandAt` prüft die vier Ecken direkt im Feld. `CalculateDistances` arbeitet auf dem Feld als einer Zeile und liefert dieselben Entfernungen wie vorher.
- **Sichtlinie:** `HasLineOfSight` prüft in Schritten von 8 Pixeln. Eine Wand ist 16 breit und kann nicht übersprungen werden. Die Zellen werden direkt im Feld geprüft, ohne `IsSolidAt` aufzurufen. Das Ergebnis ist dasselbe.
- **Bewegen:** `MoveActor` prüft die vier Ecken direkt (`STANDS_AT`, dieselben Ecken wie `CanStandAt`) und überspringt eine Achse ohne Bewegung. Beim Auseinanderschieben und bei Treffern von Schüssen werden weit entfernte Gegner mit einem einfachen Abstandsvergleich je Achse aussortiert, bevor der genaue Abstand berechnet wird.

### Karte und Beute

- **Karte:** Wechselt der Spieler die Zelle, berechnet das Spiel in einem Bild mit `frame % 8 == 0` die Entfernungen (`CalculateDistances`). Die Karte wird erst im Bild mit `frame % 8 == 4` aufgedeckt (`explorePending`, `ExploreMap`). Beides zusammen in einem Bild war bei 30 Gegnern fast immer zu viel. `ExploreMap` begrenzt den Ausschnitt auf die Karte und liest die Zeilen direkt.
- **Beute:** Ein besiegter Gegner lässt Beere und Erfahrungskugeln nicht sofort fallen, sondern während seiner Ohnmacht (`lootLeft`, `DropLoot`), höchstens `LOOT_PER_FRAME` (4) Kugeln pro Bild. Spätestens im letzten Bild der Ohnmacht fällt alles.

## 7. Noch offen

- Schwierigkeit in den hohen Etagen ausgiebig testen
