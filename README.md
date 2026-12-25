# Pokémon Infinity Dungeon

Ein Dungeon-Crawler im Weltraum für den Game Boy Advance, gebaut auf Basis von [pret/pokeemerald](https://github.com/pret/pokeemerald).

![Titelbild](docs/images/titel.png)

Du wählst einen zufällig ausgewürfelten Starter und kämpfst dich in Echtzeit durch zehn verschiedene Höhlen, die jedes Mal anders aussehen. Der Normalmodus endet nach 50 Etagen mit einem Endboss, der Endlosmodus öffnet sich danach und hört nie auf. Jeden Tag gibt es eine neue Tages-Challenge, in zwei Zeitmodi spielst du mit Stoppuhr oder gegen einen Countdown, und im Boss Rush kommen alle 22 Bosse in zufälliger Reihenfolge. In jedem Modus läuft ein Timer mit, und die Rekorde zeigen deine besten Zeiten. Wer verliert, macht am letzten Speicherpunkt weiter, im Endlosmodus gibt es alle 25 Etagen einen. Dort werden die Gegner ohne Obergrenze immer stärker, und ab Etage 30 sind auch Fusionen darunter. Dabei sind alle 1025 Pokémon von Kanto bis Paldea und die Regionalformen. Im Challenge-Modus legst du Typ und Region der Starter fest. Was du besiegst und rettest, landet im Pokédex und wird als Starter spielbar. Schillernde Pokémon gibt es in drei Stufen, sie lassen sich fangen und bringen Glück. Im Endlosmodus kannst du Pokémon mit DNA-Keilen verschmelzen. Mega-Entwicklung und Terakristallisierung machen dein Pokémon in jedem Modus stärker. Manche Truhen sind Fallen. Bosse haben eigene Angriffe, Helfer eigene Rollen, und 32 Erfolge warten. Die Pause zeigt dein Pokémon mit allen Werten, Tera-Stücke lassen sich sammeln und wechseln, Truhen verbergen zehn verschiedene Fallen, ab Etage 80, im Normalmodus ab 41, wird es richtig hart, und seltene Portale springen 10 oder 20 Etagen weiter.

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

Werte, Icons und Rufe der Pokémon stammen aus Pokémon Gangster Outbreak (mit der Balance von Pokémon Tribunal Arma) und damit aus der pokeemerald-expansion: "Based off RHH's pokeemerald-expansion 1.17.2 https://github.com/rh-hideout/pokeemerald-expansion/"
