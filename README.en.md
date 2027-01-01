<p align="center">
  <img src="docs/banner.jpg" alt="VEXX Recompiled – the Xbox game as a Windows program, built from your own disc" width="100%">
</p>

<p align="center">
  <b>VEXX (Xbox, 2003) runs as a native Windows program – built from your own disc image.</b><br>
  No emulator: the game code is translated to C on your PC and compiled into an exe.
</p>

<p align="center">
  <a href="https://github.com/Barry2040/vexx-recompiled/releases/latest"><b>⬇ Download the launcher</b></a>
  &nbsp;·&nbsp;
  <a href="README.md">Deutsch</a>
</p>

<p align="center">
  <a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
</p>

> [!WARNING]
> **Vibe-coded:** This project was made with AI help (Claude) by "vibe coding" – in conversation,
> step by step, without classic code reviews. It may therefore **contain bugs**.
> What has really been tested is listed below under [Status](#-status). Use at your own risk.

> [!IMPORTANT]
> **No game data:** This repository contains neither game data nor game code. Both are made on your PC from your own ISO.

| Choose ISO | Play |
|---|---|
| <img src="docs/launcher-iso.png" alt="Launcher: page for choosing the ISO"> | <img src="docs/launcher-spielen.png" alt="Launcher: page with Play button, language and display"> |

---

## ✨ Features

| | |
|---|---|
| 🚀 **Launcher** | Choose the ISO, wait, play. The compiler and tools come with the package and are checked by SHA-256. Under "Steam" you add VEXX to your Steam library and choose whether Steam opens the launcher first or the game directly |
| 🎨 **Graphics** | 480p to 4K, really drawn at that resolution and not just scaled up. Optional 16:9 widescreen with more view to the sides, up to 16x sharper textures, anti-aliasing (FXAA) and VSync. Films are sharpened when scaled up. Own Direct3D 11 renderer, window or full screen (F11) |
| 🔊 **Sound** | Volume from mute to 100 % for everything together. Music, effects and speech are set separately in the game under Options, Sound |
| 🧭 **In-game menu** | `F1` opens it at any time: saves, picture and sound, controls and mods. Picture and volume change at once behind the menu, without a restart |
| ⚡ **Speed** | 60 FPS, in Full HD in the open level Timberdale and in 4K in the main hall (measured on one PC) |
| 🎮 **Controls** | Xbox controller or keyboard and mouse. Keys freely assignable, camera with the mouse, speed adjustable |
| 💾 **Saves** | As on the console, plus anywhere: `F5` quick-saves, `F9` loads, and the menu has five more slots with a preview picture. Everything is in the `saves` folder |
| 🧩 **Mods** | Invulnerable, infinite lives, full power and game speed from 50 to 200 %. Can be switched on and off in the menu at any time; all switch off when you quit |
| 🌐 **Languages** | In the game English, German, French, Spanish, Italian and Portuguese, with the US disc English only. The launcher speaks the same six languages and follows the language you choose for the game; English by default |

## 🚀 Getting started

**You need**
- Windows 10 or 11 (64-bit) and a graphics card with Direct3D 11
- an ISO of your VEXX disc from **Europe** (En, Fr, De, Es, It, Pt) or the **USA** (English only) – the launcher refuses other releases
- about 4 GB of free space

**How to**
1. Download the [latest release](https://github.com/Barry2040/vexx-recompiled/releases/latest) and unpack it to a folder you can write to.
2. Start `VEXX Launcher.exe`.
3. Choose the ISO and wait until **"Play"** appears.

The ISO stays unchanged and is sent nowhere. To remove everything, delete the folder.

> [!NOTE]
> The exe is not signed. Windows SmartScreen or a virus scanner may warn on first start.

> [!NOTE]
> By default the picture stays 4:3 as on the Xbox. Switch on widescreen with `F1` under "Picture and sound". You then see more of the game world; displays sit at the screen edge, dialogues stay in the middle, and everything keeps its shape. Films stay 4:3.

> [!NOTE]
> Quick saves and slots belong to the version that made them. A new version may refuse them; the game's normal saves stay valid. So save in the game too before an update.

> [!TIP]
> The tutorial does not save, as in the original. The first save is made after the first Wraithheart after it.

## 🎮 Controls

This is the default. With `F1` under "Controls" you can assign every key yourself.

| Action | Keyboard and mouse |
|---|---|
| Walk | `W` `A` `S` `D` |
| Camera | Mouse or `I` `J` `K` `L` |
| A (jump) | `Space` or `Z` |
| X, B | left, right mouse button or `C` `X` |
| Y | `V` |
| Shoulder buttons | `1` `3` |
| White, Black | `Q` `E` |
| Start, Back | `Enter` `Backspace` |
| Menu: saves, picture and sound, controls, mods | `F1` (controller: press both sticks) |
| Quick save, load | `F5` `F9` |
| Full screen | `F11` |

## 📋 Status

<img src="docs/progress-en.png" alt="Game progress: tutorial, Rift Hub and world 1 Timberdale tested, worlds 2 to 6 open" width="100%">

| Area | Status |
|---|---|
| Title menu, loading, pause menu, inventory | ✅ tested |
| Tutorial level | ✅ played to the end |
| Timberdale | ✅ completed, runs without problems |
| Rift Hub, saving and loading | ✅ tested |
| Quick saves and slots | ✅ main hall, Timberdale, in between, from the title screen and ten times in a row |
| Widescreen | ✅ title menu, main hall, Timberdale, dialogues, pause menu, inventory |
| Mods | ✅ lives, power and speed, on and off several times – 🔶 Invulnerable switches, but not yet tried in a fight |
| Menu with mouse or controller | ⬜ untested, tested with keyboard |
| Keyboard, own keys | ✅ tested |
| Camera with the mouse | 🔶 turning and height measured in the game, but only with simulated movements |
| Xbox controller | ✅ played with a real device |
| Sound | ✅ fine while playing, no dropouts, no clipping |
| US disc | 🔶 title menu, new game up to the tutorial, `F1`, `F5` and `F9` – widescreen, mouse camera and everything after untested |
| Handhelds (Windows) | 🔶 one report from a device with a Ryzen Z1 Extreme, speed and controls not confirmed yet |
| Later worlds | ⬜ untested |
| Slower PCs | ⬜ untested |
| Picture comparison with a real Xbox | ⬜ open |

For testing, the shard counter was set to 98 in both levels and Timberdale was started directly for the save test.

**Known:** The title menu crashed once during testing. A guard is built in, but the cause is not proven. Two games at once do not work; the second one quits.

**Found a bug?** Click **Report a bug** at the bottom right of the launcher. It packs logs and system facts into `vexx-report.zip`, without saves, game data or paths with your name, and opens the [form on GitHub](https://github.com/Barry2040/vexx-recompiled/issues/new?template=bug.yml). Attach the file there.

## 🔧 How it works

1. The launcher unpacks the ISO and checks the game program (`default.xbe`). The sources contain addresses of the European release; for the US release `tools/setup.py` writes copies with its addresses from [`config/us.json`](config/us.json).
2. [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) statically translates the Xbox x86 code to C.
3. [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) compiles it together with runtime and renderer into `vexx.exe`.

| Folder | Contents |
|---|---|
| [`launcher/`](launcher) | Launcher (C#, WPF) and its self-drawn background picture |
| [`src/`](src) | Program start, Direct3D 11 renderer, menu, keys and mouse, save slots and functions replaced by hand |
| [`patches/`](patches) | Changes to xboxrecomp, e.g. faster vertex programs |
| [`tools/`](tools) | Setup from the ISO, packaging, profiler |
| [`config/`](config) | Entry addresses the analysis does not find on its own, and the addresses of the US release |

## 🛠️ Development

You need [Git](https://git-scm.com/) with Git Bash and Windows 10/11. In Git Bash:

```bash
git clone https://github.com/Barry2040/vexx-recompiled.git && cd vexx-recompiled
git clone --branch v0.19.0 -c core.autocrlf=false https://github.com/sp00nznet/xboxrecomp.git
git -C xboxrecomp apply ../patches/xboxrecomp.patch
bash launcher/build.sh
```

Then start `VEXX Launcher.exe` and choose the ISO; it also downloads the compiler. After changes to `src/`, `bash build.sh` rebuilds.
`python tools/package.py VERSION` makes the player package in `dist/`; it stops as soon as game data would end up in it.

## 🔒 Privacy

Everything runs on your PC. The launcher only downloads the tools from GitHub and PyPI, and on each start asks GitHub whether there is a new version; if so, it shows a link at the bottom right. As with any download, these providers see your IP address; nothing else is sent.

## 📄 License

The code of this project is under the [MIT License](LICENSE). The changes to xboxrecomp in [`patches/`](patches) fall under its licenses (MIT, parts from xemu LGPL 2.1 or later). The license does not cover the game: you need your own disc for it.

## 🙏 Sources & thanks

| Project | Used for | License |
|---|---|---|
| [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) | Translator and runtime | MIT, parts from [xemu](https://github.com/xemu-project/xemu) LGPL 2.1 or later |
| [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) | Compiler | see project |
| [CMake](https://cmake.org), [Ninja](https://ninja-build.org), [Capstone](https://www.capstone-engine.org) | Building and disassembling | see projects |

VEXX and all related trademarks belong to their respective owners. This project is unofficial and not affiliated with them. Use only a copy of your own disc.
