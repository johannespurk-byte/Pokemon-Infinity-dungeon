# Pokémon Infinity Dungeon

Ein Dungeon-Crawler im Weltraum für den Game Boy Advance, gebaut auf Basis von [pret/pokeemerald](https://github.com/pret/pokeemerald).

![Titelbild](docs/images/titel.png)

**[Neueste Version herunterladen](https://github.com/johannespurk-byte/Pokemon-Infinity-dungeon/releases/latest)** · **[Spielanleitung lesen](docs/ANLEITUNG.md)**

Du wählst einen zufällig ausgewürfelten Starter und kämpfst dich in Echtzeit durch zehn verschiedene Höhlen, die jedes Mal anders aussehen.

| Starterwahl | Bosskampf | Mega-Entwicklung |
| --- | --- | --- |
| ![Starterwahl](docs/images/starterwahl.png) | ![Bosskampf](docs/images/boss.png) | ![Mega-Entwicklung](docs/images/megaentwicklung.png) |

## Spielmodi

| Modus | Darum geht es |
| --- | --- |
| Normalmodus | 50 Etagen bis zum Endboss |
| Endlosmodus | Hört nie auf, die Gegner werden ohne Obergrenze stärker. Öffnet sich nach dem Normalmodus |
| Tages-Challenge | Jeden Tag eine neue Aufgabe mit eigener Bedingung |
| Eigene Regeln | Du legst Typ und Region der Starter fest |
| Stoppuhr | 20 Etagen, so schnell du kannst |
| Countdown | Gegen die Zeit, jeder Sieg bringt neue Sekunden |
| Boss Rush | Alle 22 Bosse in zufälliger Reihenfolge |

In jedem Modus läuft ein Timer mit, und die Rekorde zeigen deine besten Zeiten.

## Das steckt drin

- **Alle 1025 Pokémon** von Kanto bis Paldea und 57 Regionalformen, mit Laufbildern in vier Richtungen und großen Bildern in den Menüs
- **Sammeln:** Was du besiegst und rettest, landet im Pokédex und wird als Starter spielbar. Shinys gibt es in drei Stufen, sie bringen Glück
- **Verwandlungen:** Mega-Entwicklung, Terakristallisierung mit 18 Tera-Stücken und Fusionen mit DNA-Keilen
- **22 Bosse** mit eigenen Angriffen, Fähigkeiten und einer zweiten Phase
- **Helfer** mit vier Rollen, die du unterwegs rettest oder fängst
- **Truhen** mit Boni, seltenen Funden und zehn verschiedenen Fallen
- **Dauerhafter Fortschritt** mit Sternenstaub, Sternenshop und 32 Erfolgen
- **Zehn Höhlen** mit eigenem Wetter und dreizehn eigenen Musikstücken

## Installieren

Der Download enthält nur einen Patch, keine ROM. Du brauchst eine eigene **englische** ROM von Pokémon Smaragd (USA, Europe).

1. Lade die ZIP-Datei [der neuesten Version](https://github.com/johannespurk-byte/Pokemon-Infinity-dungeon/releases/latest) herunter und entpacke sie.
2. Öffne ein Programm für BPS-Patches, zum Beispiel Floating IPS (Flips) oder Rom Patcher JS.
3. Wähle die `.bps`-Datei als Patch und deine Smaragd-ROM als Original.
4. Öffne das Ergebnis in einem GBA-Emulator. Getestet ist es mit mGBA.

| Datei | MD5 |
| --- | --- |
| Original, Pokémon Smaragd (USA, Europe) | `605b89b67018abcea91e693a4dd25be3` |
| Fertiges Spiel v1.0 | `af086749c04255d9d813936c01e6e5f6` |

**Klappt es nicht?** Meist ist es die falsche ROM: Mit der deutschen Version funktioniert der Patch nicht. Fang außerdem mit einem neuen Spielstand an. Fragt der Emulator nach dem Speichertyp, nimm Flash mit 128 KB.

## Doku

| Seite | Inhalt |
| --- | --- |
| [Spielanleitung](docs/ANLEITUNG.md) | Schnellstart, Modi, Kampf, Gegner, Items, Team und Tipps |
| [Entwicklung](docs/ENTWICKLUNG.md) | Aufbau des Codes, Werte anpassen, Pokémon, Grafik und Musik |
| [INSTALL.md](INSTALL.md) | Werkzeuge einrichten (auf Englisch, vom Originalprojekt) |

## ROM selbst bauen

Wenn die Werkzeuge aus [INSTALL.md](INSTALL.md) eingerichtet sind:

```bash
make -j$(nproc)
```

Danach liegt `Pokemon-Infinity-dungeon.gba` im Projektordner. Die ROM selbst wird nicht ins Repository hochgeladen.

## Hinweis

Dies ist ein kostenloses Fanprojekt und darf nicht verkauft werden. Pokémon gehört Nintendo, Creatures und GAME FREAK, sie haben mit diesem Projekt nichts zu tun. Die Grundlage stammt vom Projekt [pret](https://pret.github.io/).

Werte, Bilder und Rufe der Pokémon stammen aus Pokémon Gangster Outbreak (mit der Balance von Pokémon Tribunal Arma) und damit aus der pokeemerald-expansion: "Based off RHH's pokeemerald-expansion 1.17.2 https://github.com/rh-hideout/pokeemerald-expansion/"
