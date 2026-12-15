# Pokémon Infinity Dungeon

Ein endloser Dungeon-Crawler im Weltraum für den Game Boy Advance, gebaut auf Basis von [pret/pokeemerald](https://github.com/pret/pokeemerald).

![Titelbild](docs/images/titel.png)

Du wählst einen zufällig ausgewürfelten Starter und kämpfst dich in Echtzeit durch Höhlen, die jedes Mal anders aussehen. Wer verliert, fängt von vorn an.

| Starterwahl | Attacke wählen | Bosskampf |
| --- | --- | --- |
| ![Starterwahl](docs/images/starterwahl.png) | ![Attacke wählen](docs/images/attackenwahl.png) | ![Bosskampf](docs/images/boss.png) |

## Doku

- [Spielanleitung](docs/ANLEITUNG.md): Steuerung, Gegner, Items, Team und Tipps
- [Entwicklung](docs/ENTWICKLUNG.md): Aufbau des Codes, Werte anpassen, Grafik und Musik ändern
- [INSTALL.md](INSTALL.md): Werkzeuge einrichten (auf Englisch, vom Originalprojekt)

## ROM bauen

Wenn die Werkzeuge aus [INSTALL.md](INSTALL.md) eingerichtet sind:

```bash
make -j$(nproc)
```

Danach liegt `Pokemon-Infinity-dungeon.gba` im Projektordner. Die ROM selbst wird nicht ins Repository hochgeladen.

## Hinweis

Dies ist ein privates Fanprojekt. Pokémon gehört Nintendo, Creatures und GAME FREAK. Die Grundlage stammt vom Projekt [pret](https://pret.github.io/).
