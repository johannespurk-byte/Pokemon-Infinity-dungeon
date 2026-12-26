# Pokémon Infinity Dungeon

Ein Dungeon-Crawler im Weltraum für den Game Boy Advance, gebaut auf Basis von [pret/pokeemerald](https://github.com/pret/pokeemerald).

![Titelbild](docs/images/titel.png)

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

## Doku

| Seite | Inhalt |
| --- | --- |
| [Spielanleitung](docs/ANLEITUNG.md) | Schnellstart, Modi, Kampf, Gegner, Items, Team und Tipps |
| [Entwicklung](docs/ENTWICKLUNG.md) | Aufbau des Codes, Werte anpassen, Pokémon, Grafik und Musik |
| [INSTALL.md](INSTALL.md) | Werkzeuge einrichten (auf Englisch, vom Originalprojekt) |

## ROM bauen

Wenn die Werkzeuge aus [INSTALL.md](INSTALL.md) eingerichtet sind:

```bash
make -j$(nproc)
```

Danach liegt `Pokemon-Infinity-dungeon.gba` im Projektordner. Die ROM selbst wird nicht ins Repository hochgeladen.

## Hinweis

Dies ist ein privates Fanprojekt. Pokémon gehört Nintendo, Creatures und GAME FREAK. Die Grundlage stammt vom Projekt [pret](https://pret.github.io/).

Werte, Bilder und Rufe der Pokémon stammen aus Pokémon Gangster Outbreak (mit der Balance von Pokémon Tribunal Arma) und damit aus der pokeemerald-expansion: "Based off RHH's pokeemerald-expansion 1.17.2 https://github.com/rh-hideout/pokeemerald-expansion/"
