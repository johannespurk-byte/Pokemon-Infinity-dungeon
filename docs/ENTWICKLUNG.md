# Entwicklung

## Wo liegt was?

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

Mit dem Originalspiel verbunden ist das vor allem in `src/intro.c`, das das eigene Intro startet. `src/sound.c` und `src/pokemon_icon.c` haben je eine zusätzliche Funktion für die neuen Pokémon. Das originale Hauptmenü in `src/main_menu.c` und das Optionsmenü werden nicht mehr benutzt. Steht `INFINITY_DUNGEON_MODE` auf `FALSE`, startet wieder das normale Pokémon Emerald.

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
| Länge des Normalmodus, Belohnung beim Sieg | `NORMAL_MODE_FLOORS`, `VICTORY_STARDUST` |
| Schwierigkeit des kürzeren Normalmodus | `GetDepth` mit `NORMAL_MODE_SCALE` und `NORMAL_MODE_EASY`: Etage 50 ist so schwer wie Etage 100 im Endlosmodus |
| Startlevel | `START_LEVEL` |
| Ab wann und wie oft B gewählt wird | `SPECIAL_B_LEVEL`, `ATTACK_CHOICE_INTERVAL` |
| Level und Stärke von A | `sLevelsA`, `sPowersA`, `sMaxMovePowersA` |
| Ladezeit und Stärke der Wirkungen von B | `sPatterns` |
| Welche Attacke welche Wirkung hat | `sAttackPatterns`, sonst `GetAttackPattern` |
| Lauftempo | `CalcPlayerSpeed`, `CalcEnemySpeed`, `PLAYER_SPEED_PERCENT` (Spieler +15 %), `GAME_SPEED_PERCENT` (alle Läufer und Schüsse +10 %, Schüsse fliegen gleich weit) |
| Anzahl und Level der Gegner | `SpawnEnemies` |
| Horden, Totems, Megas und Legendäre, Häufigkeit und Stufe der Shinys | `SpawnSpecials`, `sEnemyKinds` |
| Was Glück bewirkt | `GetLuck` und alle Stellen, die es benutzen |
| Wie oft Gegner angreifen | `shootTimer` und `attackTimer` in den Funktionen der Gegner |
| Wie die Gegner im Endlosmodus weiter wachsen | `ENDLESS_FLOOR`, `ENDLESS_LEVELS`, `ENDLESS_PERCENT`, `GetFloorLevel`, `GetEnemyEndlessPercent` |
| Höchstes Level des Spielers | `PLAYER_MAX_LEVEL`, `GetMaxLevel` |
| Fusionen als Gegner | `FUSED_ENEMY_FLOOR`, `SpawnFusion`, Chance in `SpawnSpecials` |
| Speicherpunkte im Endlosmodus | `CHECKPOINT_FLOORS`, `IsCheckpoint` |
| Preis und Höchstzahl der DNA-Keile | `SPLICER_PRICE`, `MAX_SPLICERS`, Chance in `OpenChest` |
| Wie starke Arten auf welcher Etage vorkommen | `sEnemyStatTotals` |
| Bosse, ihre drei Angriffe (der dritte ab der zweiten Leiste) und ihre Fähigkeit | `sBosses` |
| Ablauf der Boss-Angriffe | `UpdateBossAttack`, Pause dazwischen in `UpdateBoss` |
| Fähigkeit des Spielers (+30 % bei wenig KP) | `GetPinchAbilityName`, `IsInPinch`, `PINCH_PERCENT` in `HurtEnemy` |
| Fähigkeiten der Bosse: Name, Text, Wirkung | `sBossAbilities`, abgefragt mit `HasBossEffect` und `IsBossEffectActive`; Schaden in `ApplyBossDefense` |
| Statuseffekte: Chance, Dauer, Schaden | `sStatuses` |
| Rollen der Begleiter | `sTypeRoles`, `sRoles`, `HEAL_INTERVAL` |
| Erfolge | `sAchievements`, ausgelöst mit `UnlockAchievement` |
| Erfahrung pro Gegner (zurzeit 50 %) | `EXP_PERCENT` in `DropExpOrbs` |
| Preis der Starter im Pokédex | `GetDexPrice`, gekaufte stehen in `sSave.unlocked` (`IsUnlocked`) |
| Gefangene Shinys und Freigeschaltete als zufällige Starter | `AddSpecialStarter`, `SPECIAL_STARTER_CHANCE` (jeweils 1 zu 4 je Typ) |
| Farben der Minikarte | `MAP_COLOR_FLOOR` und die Werte daneben |
| Inhalt der Truhen | `sChestItems`, `OpenChest` |
| Fallen in Truhen | `sTrapChances`, `SpringTrap` |
| Level für Mega und Tera | `MEGA_LEVEL`, `TERA_LEVEL`, für die Tages-Challenge mit `_DAILY` |
| Farben der Tera-Typen | `sTeraColors` |
| Auswahl der Starter | `GenerateStarters`, `sStarterStatTotals` |
| Endentwicklung wählen (SELECT) | `HasSeveralFinalForms`, `GetFinalForm`, `ChangeFinalForm`, `PrintFinalForm` |
| Stoppuhr und Countdown | `STOPWATCH_FLOORS`, `STOPWATCH_STARDUST`, `COUNTDOWN_START` und folgende, `GetFloorTime`, `UpdateClock` |
| Boss Rush | `RUSH_START_LEVEL` und die Werte daneben, `ShuffleBosses`, `OfferRushHelpers`, abgefragt mit `sBossRush` |
| Rekorde der Modi mit Zeit | `GetRecordMode`, `UpdateBestFloor`, `UpdateBestTime`, `DrawRecordModes` |
| Tages-Challenge: Ziele, Belohnung, Bedingungen | `sDailyGoals`, `sDailyStardust`, `sConditions` |
| Welcher Tag welche Regeln hat | `SetUpDailyChallenge` |
| Was eine Bedingung bewirkt | alle Stellen mit `HasCondition` |
| Regeln der Challenge | `IsAllowedStarter`, `sMonoTypeLimits` |
| Stärke der Schwierigkeitsstufen | `sEnemyHpFactors`, `sEnemyAttackFactors` |
| Name und Jahr im Titelbild | `sText_Copyright` in `src/infinity_intro.c` |
| Reihenfolge der Höhlen | `GetCaveTheme`, `sCaveSteps` |
| Musik, Typen und Formen einer Höhle | `sThemeSongs`, `sThemeTypes`, `sThemeLayouts` |
| Musik der Etagen und Bosse | `sFloorSongs`, `GetFloorSong`, `GetBossSong` |
| Epische Musik bei legendären Pokémon | `UpdateLegendSong`, `IsLegendEnemy` |
| Wetter einer Höhle | `sThemeWeathers`, `SetUpWeather`, `UpdateWeather` |
| Fusion trennen | `SplitFusion`, `DrawSplitPreview` |
| Neue Attacken nach Fusion und Trennen | `ReassignAttacks` |
| Tera in der Pause aus- und einschalten | `ToggleTera`, `teraOff` in `struct RunExtra` |
| Aufbau der Etagen | `GenerateFloor` und die Funktionen davor |

Zeiten werden in Bildern gezählt, 60 sind etwa eine Sekunde.

`MAX_ENEMIES` darf höchstens 32 sein (wegen `hitMask`). `FLOORS_PER_CAVE` muss ein Vielfaches von `FLOORS_PER_BLOCK` sein.

## Neue Höhle hinzufügen

1. In `dev_scripts/infinity_dungeon_gfx.py` die Farben bei `THEMES` und `SPACE` eintragen und die Verzierungen in `cave_tiles` zeichnen. Dann das Skript starten.
2. In `src/infinity_dungeon.c` einen Wert vor `THEME_COUNT` ergänzen und alle Tabellen mit `[THEME_COUNT]` erweitern.
3. `sCaveSteps` anpassen: Keine der Zahlen darf mit `THEME_COUNT` einen gemeinsamen Teiler haben, sonst wiederholen sich Höhlen zu früh.

## Pokémon

Das Spiel benutzt eigene Nummern (`MON_...` und `ATTACK_...`) und eigene Tabellen. Die Originaltabellen von Emerald kennen nur die Pokémon bis Hoenn und bleiben unverändert. Bis 1025 entsprechen die Nummern dem Nationalen Pokédex, danach folgen die Regionalformen.

Die Daten werden aus der fertig gebauten ROM von Pokémon Gangster Outbreak gelesen. So übernimmst du dort geänderte Werte:

```bash
python3 dev_scripts/infinity_dungeon_mons.py "/pfad/zu/Pokemon Gangster Outbreak"
make -j$(nproc)
```

Entwicklungen, die dort fehlen, stehen in `EXTRA_EVOLUTIONS` im Skript: Ninjatom als zweite Endform von Nincada (Level 20) und Salmagnis als Entwicklung von Barschuft (Level 32).

Die Positionen der Werte stehen oben im Skript und passen zur pokeemerald-expansion 1.17.2. Bei einer anderen Version müssen sie vielleicht angepasst werden.

Die deutschen Namen stehen in `dev_scripts/infinity_dungeon_names_de.txt`, je Zeile `Englisch=Deutsch`. Ein Pokémon-Name darf höchstens 12 Zeichen haben, eine Attacke 16. Nach einer Änderung muss das Skript neu laufen.

Die großen Bilder (64x64, zwei Animationsbilder) stehen in `sMonFronts` und liegen gepackt im ROM. `LoadInfinityMonFront` lädt immer nur eins, bei Shinys mit den Farben ihrer Stufe. Starterwahl und Pokédex zeigen damit das Pokémon unter dem Cursor (`ShowFront`), im Pokédex als Schatten, wenn es noch nicht entdeckt ist. Die Mega-Formen stehen in `sMegaFronts`. `MakeInfinityFront` rechnet auch die Farben von Fusionen aus. Die Pause (`CreatePauseFront`) leiht sich eine Palette, die gerade kein Sprite benutzt, und gibt sie in `DestroyPausePicture` zurück. Fehlt der Platz dafür, zeigt sie das vergrößerte Bild aus dem Dungeon. Auf Boss-Etagen kommt vor dem Kampf die Ankündigung (`PHASE_BOSS_INTRO`): `DrawBossIntro` zeichnet den Text, `StartBossIntro` lässt das Bild auf doppelte Größe wachsen, und nach `BOSS_INTRO_FRAMES` Bildern oder einem Tastendruck geht es los. Pause und Ankündigung benutzen beide `CreateDungeonFront`. Die Bilder kommen aus den Quelldateien von Gangster Outbreak, das Projekt muss dafür nicht gebaut sein und wird nicht verändert. Nach `infinity_dungeon_mons.py` ausführen:

```bash
python3 dev_scripts/infinity_dungeon_fronts.py "/pfad/zu/Pokemon Gangster Outbreak"
python3 dev_scripts/infinity_dungeon_actors.py
```

Im Dungeon benutzt das Pokémon des Spielers die Laufbilder aus `sMonWalks` und `sMegaWalks`: je zwei für unten, oben und links, bei `WALK_RIGHT` auch für rechts, sonst wird links gespiegelt. `WALK_BIG` sind große Legendäre mit 64x64. `CreatePlayerWalk` entpackt sie in den Heap (`walkPics`), `UpdatePlayerWalk` kopiert das passende Bild ins VRAM. Pokusan und einige Mega-Formen haben keine, dann bleibt es beim Icon (`CreatePlayerIcon`). Jedes Laufbild hat eigene Farben und braucht die letzte freie Palette (`TAG_SHINY`), für Gegner und Helfer reicht es nicht. Das seltene Portal nimmt dann die Palette einer Aura, die niemand auf der Etage hat (`FindSpareAura`).

Alle anderen im Dungeon (Gegner, Bosse, Helfer, Gefangene) benutzen `sActors` und `sMegaActors`. Diese Bilder teilen sich sechs Paletten, die `infinity_dungeon_actors.py` passend zu allen Laufbildern berechnet (braucht numpy). Große Legendäre sind dort auf 32x32 verkleinert, wer keine Laufbilder hat, bekommt sein Icon mit den neuen Farben (`ACTOR_ICON`). `LoadInfinityActorPalettes` ersetzt damit auf jeder Etage die Paletten der Icons, deshalb darf dort kein normales Icon mit diesen Paletten stehen. `CreateInfinityActor` und `UpdateInfinityActor` kümmern sich um die Sprites, `LoadInfinityActorColors` um Shinys und Fusionen. Bosse und andere vergrößerte Gegner werden über ihre zweite Affine-Animation gespiegelt.

Schillernde Pokémon haben keine eigenen Bilder: `LoadInfinityShinyPalette` rechnet die Farben ihrer Palette um, für jede Stufe anders. Mehr als 16 Sprite-Paletten gibt es nicht, deshalb benutzt ein schillernder Gegner die Palette der Totem-Aura. Beide kommen nie auf derselben Etage vor.

Das Pokémon des Spielers steht in `gInfinityPlayerMon`, ob verschmolzen oder nicht. Funktionen, die eine Nummer erwarten, bekommen dafür `MON_PLAYER` und lesen die Werte mit `GetInfinityMon`. `FuseInfinityMons` mischt Werte, Typen und Namen, `LoadInfinityFusionPalette` die Farben. Der erste Typ kommt vom Hauptteil (Form), der zweite vom Partner (Farbe). `ReassignAttacks` sucht Schuss und Attacke A deshalb zuerst beim Hauptteil, `OpenAttackMenu` bietet für B eine Attacke vom Typ des Partners (`sPlayerTypes[1]`) an. Nach jeder Änderung an `sRun.species` oder `sRunExtra.fusion` muss `UpdatePlayerMon` laufen, im Dungeon am besten über `RenewPlayerSprite`.

Eine Fusion unter den Gegnern (`KIND_FUSION`) steht genauso in `gInfinityFusedEnemy`. `species` ist ihr Hauptteil, `fusionPartner` in `struct Dungeon` der andere. `GetEnemyMon` gibt für sie `MON_FUSED_ENEMY` zurück. Das Level des Spielers passt nicht mehr in das eine Byte von `struct Run`. Der Rest steht in `levelHigh` in `struct RunExtra2`, deshalb immer `GetLevel` und `SetLevel` benutzen. `TECHNICAL_MAX_LEVEL` (5000) verhindert nur Überläufe. KP passen höchstens bis `MAX_HP` in 16 Bit, was ein Gegner darüber hinaus hätte, verringert über `toughness` seinen Schaden.

Eine Fusion benutzt die Palette `TAG_SHINY_ENEMY`, deshalb gibt es je Etage nur eine, und nie zusammen mit einem schillernden oder Totem-Pokémon.

Die Werte der Mega-Formen stehen in `sMegas`, die Datei erzeugt `infinity_dungeon_mons.py`. Gibt es mehrere, zählt die erste. `FusePlayerMon` mischt Mega-Form und Fusion, danach setzt `UpdatePlayerMon` den Tera-Typ. `sPlayerTypes` behält die Typen davor. `GetPlayerAttackType` gibt Attacke A den Tera-Typ oder nach einer Fusion `sPlayerTypes[0]`. `OpenPause` merkt sich den Tera-Typ in `pauseTeraType`, `ClosePause` verbraucht das alte Stück, wenn der Typ ein anderer ist. `MIN_DAMAGE` (2) ist der kleinste Schaden eines Treffers. `TryTransform` prüft, ob es so weit ist.

## Spielstand

Rekorde, Optionen, Sternenstaub, Verbesserungen, Pokédex, Erfolge und der Versuch vom letzten Rastplatz (`SaveRun`) stehen in `struct SaveData` und liegen im Speichersektor, den das Originalspiel für aufgezeichnete Kämpfe benutzt. Ändert sich die Struktur oder `struct Run`, muss `SAVE_VERSION` erhöht werden. Alte Spielstände gehen dann verloren. Nur neue Felder am Ende von `struct SaveData` gehen ohne neue Version, sie sind in alten Spielständen 0. Deshalb steht Neues zum Versuch in `struct RunExtra` und nicht in `struct Run`. Auch `struct RunExtra` darf nicht größer werden, denn dahinter steht die Tages-Challenge. Mega, Tera und `fusionMain` benutzen deshalb freie Bits. Was nicht mehr hineinpasst, steht in `struct RunExtra2` am Ende von `struct SaveData` (`runExtra2` und `dailyExtra2`): die gefundenen Tera-Stücke als Bitmaske über `sKits` und die Megasteine der Helfer. Dahinter steht `unlocked`, ein Bit je Pokémon, das im Pokédex gekauft wurde, dann die Rekorde der Zeitmodi und des Boss Rush, `recordTimes` (Bilder, mit `RECORD_WON` nach einem Sieg) und die Zeiten der gespeicherten Versuche (`runTime`, `dailyTime`). `MigrateTeraShards` übernimmt beim Fortsetzen alter Spielstände den einen Tera-Typ. Ein `STATIC_ASSERT` prüft, dass `struct SaveData` in den Sektor passt.

Eine Fusion benutzt das Icon des Hauptteils unverändert. `MakeInfinityFusionColors` färbt nur die Palette um (`sFusionColors`): `FindColorGroups` fasst bei beiden Pokémon die Farben mit ähnlichem Farbton zu Gruppen zusammen und sortiert sie nach Fläche, Farben mit Farbton zählen dreifach. Umrandungen und Gruppen unter einem Zwölftel der Fläche (Augen und andere Kleinigkeiten) bleiben, wie sie sind. Die bis zu drei größten Gruppen (`FUSION_GROUPS`) des Hauptteils bekommen der Reihe nach den Farbton der größten Gruppen des Partners, mit `TintColor` bei gleicher Helligkeit. Hat der Partner weniger Gruppen, fängt er wieder vorne an. `LoadInfinityFusionPalette` lädt diese Palette, bei Shinys mit Shiny-Farben. Die Vorschau `fusecol.py` im Arbeitsordner rechnet dasselbe am PC. Die Pause (`WIN_PAUSE`) benutzt die Kacheln von Banner, Ziel und Menüs mit, das Bild ist ein Sprite mit Priorität 0. Paradox-Pokémon tragen `MON_FLAG_PARADOX`.

Die Tages-Challenge hat mit `dailyRun` und `dailyExtra` einen eigenen Speicherplatz. Das Datum kommt aus der Echtzeituhr des Moduls (`ReadDailyDay`). Neue Erfolge gehören ans Ende der Liste, neue Optionen hinter `OPTION_MAP`.

## Grafik und Musik ändern

Die Skripte überschreiben ihre Ausgabedateien. Ändere deshalb das Skript und nicht nur das Bild oder die MIDI-Datei. Das Grafik-Skript braucht Python mit Pillow.

```bash
python3 dev_scripts/infinity_dungeon_gfx.py
python3 dev_scripts/infinity_dungeon_music.py
make -j$(nproc)
```

Die Musik soll nach Weltraum klingen: Synthesizer, Chor, langsames Vibrato (`mod`) auf der Melodie, viel Hall (`-R80` in `midi.cfg`), ein Techno-Beat für alle Etagen (`BEAT` mit der Kick auf jedem Schlag und der offenen Hi-Hat auf dem Offbeat, `BEAT2` mit doppelter Kick in jedem 4. Takt, `FILL` mit Snare-Wirbel in jedem 8. Takt, rollender Bass `ROLL`), eigene Boss-Beats (`BOSS_BEAT`, `BOSS_FILL`), für legendäre Pokémon das epische Stück `legend` mit Hörnern, Chor, Pauken und halbem Takt (`EPIC_BEAT`, `EPIC_FILL`), alle Tempi mal `FASTER` (1,07) und funkelnde Sterne (`stars`) auf den Rechteck-Kanälen des Game Boy. Mehr als 5 Sample-Instrumente gleichzeitig spielt das Spiel nicht, deshalb laufen Sterne, Echos und Arpeggios auf `SQUARE1`, `SQUARE2` und `WAVE`.

Das Wetter liegt auf BG3 (Priorität 1: über dem Boden, unter den Pokémon). `SetUpWeather` zeichnet beim Laden einer Etage 16 Kacheln mit je einem Teilchen (`WEATHER_TILE` in `CHARBASE_WEATHER`, hinter den Kacheln des Weltraums) und verteilt sie zufällig auf die Karte `MAPBASE_WEATHER`. Nebel benutzt stattdessen vier Dichten mit Bayer-Raster (`sFogPattern`), die über die Karte weich ineinander übergehen. Der Zufall dafür ist eigener (`NextWeatherRandom`), damit die Etagen, auch die der Tages-Challenge, gleich bleiben. `UpdateWeather` verschiebt die Ebene jedes Bild mit der Kamera, lässt sie treiben und schwanken (`speedX`, `speedY`, `sway`) und tauscht bei `twinkle` die Farben durch. Die Hardware zeichnet und mischt die Ebene halb durchsichtig (`BLDCNT_TGT1_BG3`), das kostet fast keine Rechenzeit.

Ein neues Musikstück muss außerdem hier eingetragen werden: `sound/song_table.inc`, `include/constants/songs.h`, `sound/songs/midi/midi.cfg` und `ld_script.ld`. Die vorhandenen Einträge `mus_infinity_*` dienen als Vorlage.

## Worauf man achten muss

- **ROM:** etwa 87 % von 32 MB sind belegt. Davon entfallen rund 6 MB auf die neuen Rufe, 1,7 MB auf die großen Bilder, 1,2 MB auf die Laufbilder des Spielers und 3,5 MB auf die der anderen.
- **Compiler:** Der Code wird mit `agbcc` (C89) übersetzt. Variablen müssen am Anfang eines Blocks stehen, und Warnungen brechen den Bau ab.
- **Speicher:** EWRAM ist zu etwa 95 % und IWRAM zu etwa 94 % belegt. Größere Daten gehören in den Heap (`struct Dungeon`) oder ins ROM.
- **Tempo:** Die Leisten werden getrennt vom Rest der Anzeige neu gezeichnet (`redrawBars`). Wird jedes Mal alles gezeichnet, ruckelt das Spiel. Text zu zeichnen dauert lange: Die ganze Leiste oben oder unten kostete ein ganzes Bild. Deshalb sind `redrawTop` und `redrawBottom` Bitmasken (`REDRAW_ALL`, `REDRAW_HP`, `REDRAW_LEFT`, `REDRAW_MIDDLE`, `REDRAW_RIGHT`). Bei einem Treffer, einem besiegten Gegner oder einer Abklingzeit wird nur der betroffene Teil neu gezeichnet (`RestoreHudTiles` und `RedrawHud`), höchstens einer pro Bild. Ist das Bild schon spät dran (`IsFrameLate`: nach Zeile `HUD_LAST_LINE` oder schon ein VBlank vorbei), warten die Leisten auf das nächste Bild, höchstens `HUD_MAX_WAIT` Bilder lang.
- **Gegner-Update:** Gegner weiter als `FAR_RANGE` (160 Pixel, außerhalb des Bildschirms) bewegen sich nur jedes zweite Bild, dafür doppelt so weit. Die Laufrichtung (`Enemy.angle`) wird nur jedes zweite Bild berechnet. `CanStandAt` prüft die vier Ecken direkt im Feld. `CalculateDistances` arbeitet auf dem Feld als einer Zeile und liefert dieselben Entfernungen wie vorher.
- **Sprites sortieren:** `SortSprites` in `src/sprite.c` berechnet den Sortierschlüssel jedes Sprites nur einmal pro Bild. Die Reihenfolge ist dieselbe wie im Original, aber bei vielen Sprites deutlich schneller. Dieselbe Schleife setzt auch die OAM-Koordinaten und Prioritäten. `BuildOamBuffer` ruft `UpdateOamCoords` und `BuildSpritePriorities` deshalb nicht mehr auf, das spart zwei Durchläufe über alle 64 Sprites. `AddSpritesToOamBuffer` kopiert Sprites ohne Subsprites direkt als zwei Wörter.
- **Sprites animieren:** `AnimateSprites` ruft `SpriteCallbackDummy` nicht auf. Die Affine-Funktionen laufen nur für Affine-Sprites, für alle anderen tun sie nichts. Für die Dummy-Animation setzt es nur die drei Felder zurück, die `BeginAnim` dort ändern würde. Angehaltene Animationen (`animPaused`) überspringt es ganz. Vorher setzte `ContinueAnim` dabei die Spiegel-Bits des Animationsbilds neu und machte so die Blickrichtung (`SetSpriteFacing`) der Pokémon-Symbole in den meisten Bildern rückgängig. Das Pokémon schaute deshalb fast immer nach links. Jetzt stimmt die Blickrichtung in jedem Bild.
- **Messen:** Mit Timer 3 (Vorteiler 64) hat ein Bild 4389 Takte. Wird dieses Budget überschritten, fällt ein ganzes Bild aus.
- **Text:** `GLYPH_COPY` in `src/text.c` kopiert einen Buchstaben zeilenweise, 8 Bildpunkte auf einmal, statt jeden Bildpunkt einzeln. Bildpunkte mit Farbe 0 bleiben durchsichtig. Das Ergebnis ist bildpunktgenau dasselbe wie vorher, aber ein Hinweis-Banner (`ShowBanner`) braucht jetzt nur noch einen Bruchteil eines Bildes statt mehr als ein ganzes. Das hilft auch in allen Menüs.
- **Balken:** `FillBitmapRect4Bit` in `src/blit.c` füllt eine Kachelzeile mit einer Maske auf einmal statt Bildpunkt für Bildpunkt. Das macht EXP-, KP- und Abklingbalken und das Löschen von Textstellen schneller.
- **Banner:** `ShowBanner` merkt sich nur die beiden Zeilen (`bannerLines`). `DrawBannerStep` zeichnet sie in den nächsten zwei Bildern, eine Zeile pro Bild, über `RedrawHud`. Die ganze untere Leiste (`REDRAW_ALL`) wird in drei Bildern gezeichnet, ein Teil pro Bild. Jeder Teil stellt seine eigenen Kacheln wieder her, deshalb flackert nichts.
- **Beute:** Ein besiegter Gegner lässt Beere und Erfahrungskugeln nicht sofort fallen, sondern während seiner Ohnmacht (`lootLeft`, `DropLoot`), höchstens `LOOT_PER_FRAME` (4) Kugeln pro Bild. Spätestens im letzten Bild der Ohnmacht fällt alles.
- **Sprites:** Gegner haben nur in der Nähe des Bildschirms ein Sprite, weil es weniger Sprites als Gegner geben kann. `CreateEnemySprite` lässt `ENEMY_SPRITE_RESERVE` Sprites für Schüsse und Zahlen frei. Klappt ein Sprite nicht, wartet `spriteRetryTimer` eine Weile, denn ein Fehlversuch in jedem Bild kostete bei 30 Gegnern mehrere Bilder Zeit. Die Gegner-Bilder wechseln ihr Animationsbild versetzt. Pro Bild entstehen höchstens `ENEMY_SPRITES_PER_FRAME` (2) neue Gegner-Sprites, denn eines kostet etwa ein Achtel eines Bildes. Kommen viele Gegner gleichzeitig ins Bild, erscheinen sie über ein paar Bilder verteilt.
- **Gedränge:** Höchstens `CROWD_LIMIT` (12) Gegner kommen näher als `CROWD_RANGE` (80 Pixel). Die übrigen überspringen ihr Update fast ganz (`CountCrowd`, `UpdateEnemy`). 30 Gegner rund um den Spieler liefen anfangs mit 20 Bildern pro Sekunde, jetzt mit etwa 57.
- **Sichtlinie:** `HasLineOfSight` prüft in Schritten von 8 Pixeln. Eine Wand ist 16 breit und kann nicht übersprungen werden. Die Zellen werden direkt im Feld geprüft, ohne `IsSolidAt` aufzurufen. Das Ergebnis ist dasselbe.
- **Bewegen:** `MoveActor` prüft die vier Ecken direkt (`STANDS_AT`, dieselben Ecken wie `CanStandAt`) und überspringt eine Achse ohne Bewegung. Beim Auseinanderschieben und bei Treffern von Schüssen werden weit entfernte Gegner mit einem einfachen Abstandsvergleich je Achse aussortiert, bevor der genaue Abstand berechnet wird.
- **Freie Sprites:** Findet `CreateSpriteIfFree` keinen freien Sprite, setzt es `noFreeSprite`, und Lebensbalken und Status-Symbole suchen erst im nächsten Bild wieder. Vorher ging bei vollen Sprites jeder getroffene Gegner in jedem Bild alle 64 Sprites durch.
- **Karte:** Wechselt der Spieler die Zelle, berechnet das Spiel in einem Bild mit `frame % 8 == 0` die Entfernungen (`CalculateDistances`). Die Karte wird erst im Bild mit `frame % 8 == 4` aufgedeckt (`explorePending`, `ExploreMap`). Beides zusammen in einem Bild war bei 30 Gegnern fast immer zu viel. `ExploreMap` begrenzt den Ausschnitt auf die Karte und liest die Zeilen direkt.
- **Budget:** Der VBlank-Interrupt braucht etwa ein Viertel jedes Bildes, davon der Musik-Mischer (`m4aSoundMain`) etwa 15 %. Für das Spiel bleiben etwa 3340 der 4389 Takte. Mit 30 Gegnern auf einem Haufen braucht ein Bild etwa 2700.

## Sternenstaub und Preise

Wie viel ein Gegner bringt, steht in `GainStardust`: (10 + Tiefe) × (5 + Sammler-Stufe) ÷ `STARDUST_DIVISOR` (75), mal dem Faktor seiner Art und dem Glück. Der Rest zählt als Chance auf einen Staub mehr. Die Preise im Laden kommen aus `GetShopPrice`, die Verbesserungen mit Preis und Stufen aus `sUpgrades`. Was am Rastplatz gekauft wird, trägt `BuyOffer` auch in den gespeicherten Versuch ein.

## Check auf GitHub

Der Check in `.github/workflows/build.yml` baut die ROM. Er startet nur von Hand: auf GitHub unter **Actions → CI → Run workflow**.

## Noch offen

- Schwierigkeit in den hohen Etagen ausgiebig testen
