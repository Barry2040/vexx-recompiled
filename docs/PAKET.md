# VEXX auf dem PC

Macht aus deiner eigenen Xbox-Disc-Kopie von VEXX ein Windows-Programm. Dieses Paket enthält keine Spieldaten und keinen Spielcode: Beides entsteht auf deinem PC aus deiner ISO.

**Du brauchst**
- Windows 10 oder 11, 64 Bit, und eine Grafikkarte mit Direct3D 11
- eine ISO der europäischen Fassung (En, Fr, De, Es, It, Pt) oder der amerikanischen (nur Englisch)
- etwa 4 GB freien Platz

**So geht es**
1. Das Paket in einen Ordner entpacken, in den du schreiben darfst, zum Beispiel unter „Dokumente“.
2. `VEXX Launcher.exe` starten.
3. ISO auswählen und warten, bis „Spielen“ erscheint.

**Im Spiel:** `F1` öffnet das Menü mit Spielständen, Bild und Ton (bis 4K, Breitbild, Kantenglättung, VSync, Lautstärke), Steuerung (eigene Tasten, Maus-Kamera) und Mods. `F5` speichert schnell, `F9` lädt. Diese Schnellspeicher gehören zur jeweiligen Version; speichere vor einem Update auch im Spiel selbst.

Spielstände liegen in `saves`, Protokolle in `logs`. Zum Entfernen den Ordner löschen.

# VEXX on the PC

Turns your own Xbox disc image of VEXX into a Windows program. This package contains no game data and no game code: both are made on your PC from your ISO.

**You need** Windows 10 or 11 (64-bit) with a Direct3D 11 graphics card, an ISO of the European release (En, Fr, De, Es, It, Pt) or the American one (English only), and about 4 GB of free space.

**How to** unpack this package to a folder you can write to, start `VEXX Launcher.exe`, choose your ISO and wait for "Play".

**In the game:** `F1` opens the menu with saved states, picture and sound (up to 4K, widescreen, anti-aliasing, vsync, volume), controls (your own keys, mouse camera) and mods. `F5` saves quickly, `F9` loads. These states belong to the version that made them; before an update, also save in the game itself.

Saved games are in `saves`, logs in `logs`. To remove everything, delete the folder.

---

The build tools in `toolchain/downloads` are the unchanged archives of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) (LLVM, mingw-w64, Python, BusyBox), [CMake](https://pypi.org/project/cmake/4.5.1/), [Ninja](https://pypi.org/project/ninja/1.13.2/) and [Capstone](https://pypi.org/project/capstone/5.0.9/). Their licences are inside, their sources are at these links.

Built with [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) (changes in `patches/`, licences in `xboxrecomp/LICENSES`). VEXX belongs to its rights holders; this project is not connected with them.
