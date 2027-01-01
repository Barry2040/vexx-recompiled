<p align="center">
  <img src="docs/banner.jpg" alt="VEXX Recompiled – das Xbox-Spiel als Windows-Programm, gebaut aus deiner eigenen Disc" width="100%">
</p>

<p align="center">
  <b>VEXX (Xbox, 2003) läuft als natives Windows-Programm – gebaut aus deiner eigenen Disc-Kopie.</b><br>
  Kein Emulator: Der Spielcode wird auf deinem PC nach C übersetzt und zu einer exe kompiliert.
</p>

<p align="center">
  <a href="https://github.com/Barry2040/vexx-recompiled/releases/latest"><b>⬇ Launcher herunterladen</b></a>
  &nbsp;·&nbsp;
  <a href="README.en.md">English</a>
</p>

<p align="center">
  <a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
</p>

> [!WARNING]
> **Vibe-coded:** Dieses Projekt ist mit KI-Unterstützung (Claude) im „Vibe Coding“ entstanden – also im Gespräch,
> Schritt für Schritt, ohne klassische Code-Reviews. Es kann daher **Fehler enthalten**.
> Was wirklich getestet ist, steht unten unter [Stand](#-stand). Nutzung auf eigene Gefahr.

> [!IMPORTANT]
> **Keine Spieldaten:** Dieses Repo enthält weder Spieldaten noch Spielcode. Beides entsteht erst auf deinem PC aus deiner eigenen ISO.

| ISO auswählen | Spielen |
|---|---|
| <img src="docs/launcher-iso.png" alt="Launcher: Seite zum Auswählen der ISO"> | <img src="docs/launcher-spielen.png" alt="Launcher: Seite mit Spielen-Knopf, Sprache und Anzeige"> |

---

## ✨ Funktionen

| | |
|---|---|
| 🚀 **Launcher** | ISO auswählen, warten, spielen. Compiler und Werkzeuge liegen im Paket und werden per SHA-256 geprüft. Unter „Steam“ trägst du VEXX in deine Steam-Bibliothek ein und wählst, ob Steam erst den Launcher oder direkt das Spiel öffnet |
| 🎨 **Grafik** | 480p bis 4K, wirklich so fein gezeichnet und nicht nur vergrößert. Auf Wunsch Breitbild 16:9 mit mehr Sicht zur Seite, bis zu 16-fach schärfere Texturen, Kantenglättung (FXAA) und Bildabgleich (VSync). Filme werden beim Vergrößern nachgeschärft. Eigener Direct3D-11-Renderer, Fenster oder Vollbild (F11) |
| 🔊 **Ton** | Lautstärke von stumm bis 100 % für alles zusammen. Musik, Effekte und Sprache einzeln regelst du im Spiel unter Options, Sound |
| 🧭 **Menü im Spiel** | `F1` öffnet es jederzeit: Spielstände, Bild und Ton, Steuerung und Mods. Bild und Lautstärke ändern sich sofort hinter dem Menü, ohne Neustart |
| ⚡ **Tempo** | 60 FPS, in Full HD im offenen Level Timberdale und in 4K in der Haupthalle (gemessen auf einem PC) |
| 🎮 **Steuerung** | Xbox-Controller oder Tastatur und Maus. Tasten frei belegbar, Kamera mit der Maus, Tempo einstellbar |
| 💾 **Spielstände** | Wie auf der Konsole, dazu an jeder Stelle: `F5` speichert schnell, `F9` lädt, im Menü gibt es fünf weitere Plätze mit Vorschaubild. Alles liegt im Ordner `saves` |
| 🧩 **Mods** | Unverwundbar, unendlich Leben, volle Kraft und Spieltempo von 50 bis 200 %. Im Menü jederzeit an- und ausschaltbar; beim Beenden gehen alle aus |
| 🌐 **Sprachen** | Im Spiel Englisch, Deutsch, Französisch, Spanisch, Italienisch und Portugiesisch, mit der US-Disc nur Englisch. Der Launcher spricht dieselben sechs Sprachen und wechselt mit der Sprache, die du fürs Spiel wählst; ab Werk Englisch |

## 🚀 Loslegen

**Du brauchst**
- Windows 10 oder 11 (64 Bit) und eine Grafikkarte mit Direct3D 11
- eine ISO deiner VEXX-Disc aus **Europa** (En, Fr, De, Es, It, Pt) oder den **USA** (nur Englisch) – andere Fassungen lehnt der Launcher ab
- etwa 4 GB freien Platz

**So geht es**
1. [Neueste Version](https://github.com/Barry2040/vexx-recompiled/releases/latest) herunterladen und in einen Ordner entpacken, in den du schreiben darfst.
2. `VEXX Launcher.exe` starten.
3. ISO auswählen und warten, bis **„Spielen“** erscheint.

Die ISO bleibt unverändert und wird nirgendwohin gesendet. Zum Entfernen einfach den Ordner löschen.

> [!NOTE]
> Die exe ist nicht signiert. Windows SmartScreen oder ein Virenscanner kann deshalb beim ersten Start warnen.

> [!NOTE]
> Ab Werk bleibt das Bild im Format 4:3 wie auf der Xbox. Breitbild schaltest du mit `F1` unter „Bild und Ton“ ein. Dabei siehst du mehr von der Spielwelt; Anzeigen sitzen am Bildrand, Dialoge stehen mittig, und alles behält seine Form. Filme bleiben 4:3.

> [!NOTE]
> Schnellspeicher und Plätze gehören zu der Version, mit der sie gemacht wurden. Eine neue Version kann sie ablehnen, die normalen Spielstände des Spiels bleiben gültig. Speichere deshalb vor einem Update auch im Spiel.

> [!TIP]
> Das Tutorial speichert nicht, das ist im Original so angelegt. Der erste Spielstand entsteht nach dem ersten Wraithheart danach.

## 🎮 Steuerung

So ist es ab Werk. Mit `F1` unter „Steuerung“ legst du jede Taste selbst fest.

| Aktion | Tastatur und Maus |
|---|---|
| Laufen | `W` `A` `S` `D` |
| Kamera | Maus oder `I` `J` `K` `L` |
| A (Springen) | `Leertaste` oder `Z` |
| X, B | linke, rechte Maustaste oder `C` `X` |
| Y | `V` |
| Schultertasten | `1` `3` |
| Weiß, Schwarz | `Q` `E` |
| Start, Back | `Enter` `Rücktaste` |
| Menü: Spielstände, Bild und Ton, Steuerung, Mods | `F1` (Controller: beide Sticks drücken) |
| Schnell speichern, laden | `F5` `F9` |
| Vollbild | `F11` |

## 📋 Stand

<img src="docs/progress-de.png" alt="Spielfortschritt: Tutorial, Rift Hub und Welt 1 Timberdale getestet, Welten 2 bis 6 offen" width="100%">

| Bereich | Stand |
|---|---|
| Titelmenü, Laden, Pausenmenü, Inventar | ✅ getestet |
| Tutorial-Level | ✅ bis zum Ende gespielt |
| Timberdale | ✅ abgeschlossen, läuft ohne Probleme |
| Rift Hub, Speichern und Laden | ✅ getestet |
| Schnellspeicher und Plätze | ✅ Haupthalle, Timberdale, dazwischen, aus dem Titelbild und zehnmal hintereinander |
| Breitbild | ✅ Titelmenü, Haupthalle, Timberdale, Dialoge, Pausenmenü, Inventar |
| Mods | ✅ Leben, Kraft und Tempo, mehrfach an und aus – 🔶 Unverwundbar schaltet, im Kampf aber noch nicht erprobt |
| Menü mit Maus oder Controller | ⬜ ungetestet, mit Tastatur getestet |
| Tastatur, eigene Tasten | ✅ getestet |
| Kamera mit der Maus | 🔶 Drehen und Höhe im Spiel gemessen, aber nur mit simulierten Bewegungen |
| Xbox-Controller | ✅ mit echtem Gerät gespielt |
| Ton | ✅ beim Spielen in Ordnung, keine Aussetzer, kein Übersteuern |
| US-Disc | 🔶 Titelmenü, neues Spiel bis ins Tutorial, `F1`, `F5` und `F9` – Breitbild, Maus-Kamera und alles danach ungetestet |
| Handhelds (Windows) | 🔶 Rückmeldung von einem Gerät mit Ryzen Z1 Extreme, Tempo und Bedienung noch nicht bestätigt |
| Spätere Welten | ⬜ ungetestet |
| Langsamere PCs | ⬜ ungetestet |
| Bildvergleich mit einer echten Xbox | ⬜ offen |

Der Scherbenzähler wurde beim Testen in beiden Levels auf 98 gesetzt und Timberdale für den Speichertest direkt gestartet.

**Bekannt:** Das Titelmenü ist beim Testen einmal abgestürzt. Ein Schutz ist eingebaut, die Ursache ist aber nicht bewiesen. Zwei Spiele gleichzeitig gehen nicht, das zweite beendet sich.

**Fehler gefunden?** Klick im Launcher unten rechts auf **Fehler melden**. Er packt Protokolle und Systemangaben in `vexx-report.zip`, ohne Spielstände, Spieldaten oder Pfade mit deinem Namen, und öffnet das [Formular auf GitHub](https://github.com/Barry2040/vexx-recompiled/issues/new?template=bug.yml). Dort hängst du die Datei an.

## 🔧 So funktioniert es

1. Der Launcher entpackt die ISO und prüft das Spielprogramm (`default.xbe`). Die Quellen enthalten Adressen der europäischen Fassung; für die US-Fassung schreibt `tools/setup.py` Kopien mit deren Adressen aus [`config/us.json`](config/us.json).
2. [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) übersetzt den x86-Code der Xbox statisch nach C.
3. [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) kompiliert ihn zusammen mit Laufzeit und Renderer zu `vexx.exe`.

| Ordner | Inhalt |
|---|---|
| [`launcher/`](launcher) | Launcher (C#, WPF) und sein selbst gezeichnetes Hintergrundbild |
| [`src/`](src) | Programmstart, Direct3D-11-Renderer, Menü, Tasten und Maus, Speicherplätze und von Hand ersetzte Funktionen |
| [`patches/`](patches) | Änderungen an xboxrecomp, z. B. schnellere Vertex-Programme |
| [`tools/`](tools) | Einrichtung aus der ISO, Paketbau, Profiler |
| [`config/`](config) | Einsprungadressen, die die Analyse allein nicht findet, und die Adressen der US-Fassung |

## 🛠️ Entwicklung

Nötig sind [Git](https://git-scm.com/) mit Git Bash und Windows 10/11. In Git Bash:

```bash
git clone https://github.com/Barry2040/vexx-recompiled.git && cd vexx-recompiled
git clone --branch v0.19.0 -c core.autocrlf=false https://github.com/sp00nznet/xboxrecomp.git
git -C xboxrecomp apply ../patches/xboxrecomp.patch
bash launcher/build.sh
```

Danach `VEXX Launcher.exe` starten und die ISO auswählen; er lädt auch den Compiler. Nach Änderungen an `src/` baut `bash build.sh` neu.
Das Paket für Spieler erzeugt `python tools/package.py VERSION` in `dist/`; es bricht ab, sobald Spieldaten darin landen würden.

## 🔒 Datenschutz

Alles läuft auf deinem PC. Der Launcher lädt nur die Werkzeuge von GitHub und PyPI und fragt bei jedem Start GitHub, ob es eine neue Version gibt; dann zeigt er unten rechts einen Link. Diese Anbieter sehen dabei wie bei jedem Download deine IP-Adresse, sonst wird nichts gesendet.

## 📄 Lizenz

Der Code dieses Projekts steht unter der [MIT-Lizenz](LICENSE). Die Änderungen an xboxrecomp in [`patches/`](patches) fallen unter dessen Lizenzen (MIT, Teile aus xemu LGPL 2.1 oder neuer). Das Spiel deckt die Lizenz nicht ab: Dafür brauchst du deine eigene Disc.

## 🙏 Quellen & Danke

| Projekt | Verwendet für | Lizenz |
|---|---|---|
| [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) | Übersetzer und Laufzeit | MIT, Teile aus [xemu](https://github.com/xemu-project/xemu) LGPL 2.1 oder neuer |
| [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) | Compiler | siehe Projekt |
| [CMake](https://cmake.org), [Ninja](https://ninja-build.org), [Capstone](https://www.capstone-engine.org) | Bauen und Disassemblieren | siehe Projekte |

VEXX und alle zugehörigen Marken gehören ihren jeweiligen Inhabern. Dieses Projekt ist inoffiziell und steht in keiner Verbindung zu ihnen. Nutze nur eine Kopie deiner eigenen Disc.
