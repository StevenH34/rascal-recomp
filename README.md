# Rascal

<!-- retcomm-readme-metrics -->
[![GitHub downloads (all assets, all releases)](https://img.shields.io/github/downloads/StevenH34/rascal-recomp/total)](https://github.com/StevenH34/rascal-recomp/releases)
[![GitHub downloads (latest release)](https://img.shields.io/github/downloads/StevenH34/rascal-recomp/latest/total)](https://github.com/StevenH34/rascal-recomp/releases/latest)
[![GitHub release](https://img.shields.io/github/v/release/StevenH34/rascal-recomp)](https://github.com/StevenH34/rascal-recomp/releases/latest)
<!-- /retcomm-readme-metrics -->

The current release **[v0.2.1](https://github.com/StevenH34/rascal-recomp/releases/tag/v0.2.1)** adds a macOS build for Macs with Apple Silicon. See [First launch on macOS](#first-launch-on-macos).

**[v0.2.0](https://github.com/StevenH34/rascal-recomp/releases/tag/v0.2.0)** added analog controls! No more tank controls. Just note, on first launch the game defaults with the analog controls mod off and with keyboard controls selected. So don't forget to set them. The keyboard controls are really bad right now, so don't use them. 

I haven't tested the entire game yet, so there might be bugs. If you find any feel free to open an issue. 

Enjoy!

https://github.com/user-attachments/assets/8cd376ad-544d-4b54-895a-49fd9c12fd2b

___

Static recompilation of **Rascal** built on
[psxrecomp](https://github.com/mstan/psxrecomp) and
[recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui).

Traveller's Tales' 1998 3D platformer, running natively on PC with no
emulator. Rascal jumps through time with his bubble gun to rescue his father,
the Professor, from the villainous Chronon.

| | |
|---|---|
| Players | 1 |
| Region | USA |
| Developer |	Traveller's Tales|
| Publisher | Psygnosis |
| Year | 1998 |

Scaffolded with the New Project Layout. See
`psxrecomp/docs/GAME_PROJECT_SETUP.md` for the full flow.

## Status

Current release: **[v0.2.1](https://github.com/StevenH34/rascal-recomp/releases/tag/v0.2.1)**

| Platform | Latest build |
|---|---|
| Windows x64 | [v0.2.0](https://github.com/StevenH34/rascal-recomp/releases/tag/v0.2.0) |
| macOS (Apple Silicon) | [v0.2.1](https://github.com/StevenH34/rascal-recomp/releases/tag/v0.2.1) |
| Linux | Not available yet |

| Area | Status |
|---|---|
| BIOS boot | Yes |
| Intro FMV | Yes |
| Title / menus | Yes |
| Gameplay | Yes |
| Audio / music | Yes |
| Memory card saves | Yes |
| Save states | Yes |
| Controllers | Yes |
| Full playthrough | TBD |

## Modern enhancements

The release includes these optional mods from psxrecomp. Internal Resolution is
on at 4x by default; the rest are off. Change them in the launcher. They have
not been tested individually with Rascal.

| Mod | What it does |
|---|---|
| Internal Resolution | Renders the 3D picture at up to 32 times the original resolution (4x by default) |
| PGXP Precision | Reduces polygon wobble and texture warping; needs 720p or higher |
| HD Texture Packs | Loads replacement textures (none included) |
| Image Filtering | Smooth or sharp scaling, texture and FMV filtering |
| CRT Filter | CRT colors and scanlines |
| Bezel Artwork | Shows your own image in the black borders |
| Enhanced Audio | Mixes the console's audio at higher precision |
| CD Speed | Shortens loads by speeding up the emulated CD drive; high values can cause problems |
| Fast Loading | Older load speed-up, kept for compatibility |
| Rewind | Steps back to an earlier moment (F8, or Select + R3) |
| 8 MB Main RAM | Extra memory for patches that need it |

### Analog controls

Rascal normally uses tank controls: left and right turn him, up and down walk.
This mod replaces them with movement relative to the camera, and gives you
control of the camera.

| Input | Action |
|---|---|
| Left stick | Moves Rascal relative to the camera; push further to go faster |
| Right stick left / right | Turns the camera |
| Right stick up / down | Raises or lowers the camera |
| R3 (right stick click) | Puts the camera back behind Rascal |

- The mod is off by default. Turn on **Analog Controls** in the launcher's mods.
  The controller is always in Analog mode, so there is nothing else to set.
- **Invert camera X** and **Invert camera Y** options are available.
- In normal walking, the D-pad, L2 and R2 do nothing. The D-pad still works in
  menus.
- A gamepad with two sticks is recommended. On the keyboard the arrow keys act
  as the left stick, but the right stick has no keys until you bind some.

### Skip splash screens

Press Start to skip the splash screens before the intro movie, or hold it to
skip them all. This mod is on by default; turn it off in the launcher's mods.

## Disc requirements

You need your own dump of the **USA** release, serial **SLUS-00542**, as a
`.cue` with all of its tracks:

- `Rascal (USA).cue`
- `Rascal (USA) (Track 01).bin` (data) through `Track 10` (audio). All 10
  tracks are required.

Data track (Track 01) checksums:

| | |
|---|---|
| Size | 133,471,296 bytes |
| SHA-1 | `f3987e30ec1530ad88952719cd0d24daa8a262af` |
| MD5 | `a26b29b0951b606479c26a970602c299` |
| CRC32 | `f4696a11` |

Other regions and modified or re-encoded images are not supported.

## Playing

1. Download the release zip for your platform from
   [Releases](https://github.com/StevenH34/rascal-recomp/releases)
   and extract it anywhere.
2. Run the executable. The launcher opens. On a Mac, see
   [First launch on macOS](#first-launch-on-macos).
3. Point it at your `Rascal (USA).cue` (see [Disc requirements](#disc-requirements)).
   Releases boot on the bundled OpenBIOS, so a retail BIOS is optional.
4. Adjust video, controls, and mods in the launcher if needed, then launch.

Or install and update it through [Retro Launcher](#retro-launcher).

### First launch on macOS

You need a Mac with Apple Silicon (M1 or later) and macOS 11 or later. The app is
not notarized by Apple, so macOS blocks it the first time:

1. Move **Rascal Recompiled** to your Applications folder and open it. macOS says
   it can't be opened. Close the message.
2. Open **System Settings > Privacy & Security**, scroll down and click
   **Open Anyway** next to Rascal Recompiled, then confirm.

You only do this once per download. To update, replace the app with the new one;
your saves and settings are kept.

### Where your files are

Saves, settings and installed mods are in the **game folder**:

| Platform | Game folder |
|---|---|
| Windows, Linux | The folder that holds the executable |
| macOS | `~/Library/Application Support/Rascal Recompiled` |

To open it on a Mac, choose **Go > Go to Folder** in Finder and paste the path.
Deleting the app does not delete this folder.

## Controls

Default bindings. Rebind keyboard and gamepad in the launcher's Controls page.

| PlayStation | Keyboard | Gamepad (Xbox layout) |
|---|---|---|
| D-pad | Arrow keys | D-pad |
| Left stick | Arrow keys | Left stick |
| Cross | X | A |
| Circle | S | B |
| Square | Z | X |
| Triangle | A | Y |
| L1 / R1 | Q / W | LB / RB |
| L2 / R2 | E / R | LT / RT |
| L3 / R3 | T / Y | Left / right stick click |
| Start | Enter | Start |
| Select | Right Shift | Back |

Keyboard bindings are saved to `keybinds.ini`, and gamepad mappings to
`input.ini`, in the [game folder](#where-your-files-are).

## Configuration

`game.toml` holds the shipped defaults, including the OpenGL renderer, 4:3
aspect ratio, and analog controller mode, which is fixed. Anything else you change in the launcher
is saved to `settings.toml` in the [game folder](#where-your-files-are) and takes
priority over `game.toml`. Delete `settings.toml` to go back to the defaults. On
macOS `game.toml` is replaced at every launch, so make changes in `settings.toml`.

## Saves

Memory cards are stored in `saves/` in the [game folder](#where-your-files-are), as
`card1.mcd` and `card2.mcd`. They are standard 128 KB raw PS1 memory card
images, so they also work in emulators that use raw `.mcd` cards.

### Save states

A save state stores the whole game at that moment, so you can save anywhere and
return to the exact spot. There are 12 slots. Press **F7**, or **Select + R1**
on a gamepad (Back + RB), to pause the game and open the save state menu. On a
Mac keyboard you may need to hold Fn for F7.

| Action | Keyboard | Gamepad (Xbox layout) |
|---|---|---|
| Choose a slot | Arrow keys, or `1`-`9`, `0`, `-`, `=` for slots 1-12 | D-pad or left stick |
| Save | S or Shift + Enter | X |
| Load | L or Enter | A |
| Close the menu | Esc or F7 | B |

Saving to a used slot replaces it without asking. You can change both shortcuts
in the launcher's hotkey settings.

Save states are stored in `saves/openbios/` in the game folder, or in a separate
folder if you use a retail BIOS. A state only loads under the BIOS it
was made with, and may stop loading after you update the game or change mods
such as 8 MB Main RAM. Keep your real progress in memory card saves (see
[Saves](#saves)).

<!-- retcomm-readme-launcher -->
## Retro Launcher

You can run this title **standalone** (download the release zip, point it at
your disc, play), or manage installs, updates, and disc/BIOS wiring with
**[Retro Launcher](https://github.com/RetroPortingToolKit/Retro-Launcher)** —
the Retro Compilation Manager hub for self-compiling recomps.

[Downloads](https://github.com/RetroPortingToolKit/Retro-Launcher/releases) ·
[Full README & features](https://github.com/RetroPortingToolKit/Retro-Launcher#readme)

<p align="center">
  <img src="https://raw.githubusercontent.com/RetroPortingToolKit/Retro-Launcher/main/docs/screenshots/hub-and-game-launcher.png" alt="Retro hub with a background build, next to a title’s recomp-ui launcher" width="720">
</p>

<p align="center">
  <img src="https://raw.githubusercontent.com/RetroPortingToolKit/Retro-Launcher/main/docs/screenshots/queue-and-background-build.png" alt="Background cmake build with titles queued" width="720">
</p>

Retro checks for updates, installs the prebuilt release zips, and automates
BIOS/ROM/save plumbing so you are not stuck repeating each game’s first run by hand.
<!-- /retcomm-readme-launcher -->

## Legal

You must own the original game. Disc images under `disc/` are gitignored and
must never be committed. Retail BIOS dumps are not redistributed and no C
derived from one may be committed; releases run on the bundled MIT OpenBIOS.

`generated/` (the recompiled game C) is **not committed**, because it is
derived from the copyrighted game executable. Generate it locally from your own
dump (see Quick start) and regenerate whenever seeds or the framework pin change.

Default app icon: `assets/psxrecomp.ico` (and `.png` / `.svg`) — Retro-themed controller mark from `psxrecomp/assets/`. Windows builds embed it via `APP_ICON`. The macOS app uses the same mark in Mac proportions, `packaging/macos/AppIcon.icns`, made from `icon.svg` by `packaging/macos/make_icon.sh`.

Optional box art under `launcher_assets/img/` may come from
[libretro-thumbnails](https://github.com/libretro-thumbnails/libretro-thumbnails)
(`Named_Boxarts`); see `BOXART_SOURCE.txt` when present.

## License

The original code in this repository is licensed under the
[PolyForm Noncommercial License 1.0.0](LICENSE). You may use, modify and share
it for personal, hobby, research or other noncommercial purposes. **Commercial
use is not permitted.**

This license covers only the code written for this project. It does not cover:

- the submodules, which carry their own licenses
  ([psxrecomp](psxrecomp/LICENSE): PolyForm Noncommercial 1.0.0;
  [recomp-ui](recomp-ui/LICENSE): MIT);
- the bundled OpenBIOS (MIT, see `psxrecomp/bios/OpenBIOS.LICENSE`);
- Rascal itself, its assets, or anything generated from the game executable,
  which remain the property of their respective copyright holders.

## Quick start (dev)

```bash
git submodule update --init --recursive
./psxrecomp/tools/ci/build_emitters.sh
python3 psxrecomp/psxrecomp_cli.py generate \
  --config game.toml --project-root . --disc disc/<your>.cue
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target psx-runtime
```

On an Apple Silicon Mac, use the preset for the last two commands. It uses Xcode's
compiler and keeps Homebrew libraries out. The tools need Python 3.11 or newer.

```bash
cmake --preset macos-arm64
cmake --build --preset macos-arm64
```

A development build keeps its settings next to the executable, not in Application
Support; only the packaged app does that.

Releases: because `generated/` is not committed, release builds are made
locally from your own disc. Bump `VERSION`, commit, then run:

```powershell
psxrecomp/tools/package_title_release.ps1 --channel public --platform windows
```

Pass `--toolchain-bin <dir>` if your MinGW toolchain is not in
`C:\msys64\mingw64\bin`. This regenerates the game C, builds a release
executable and writes `dist/RascalRecomp-v<version>-windows-x64.zip` with a
`.sha256` beside it. The zip contains only the compiled game, never the
generated C. Packaging settings live in `packaging/release.toml`; see
`psxrecomp/docs/RELEASING_A_TITLE.md`.

The macOS release is made on an Apple Silicon Mac with one command, which writes
`dist/RascalRecomp-v<version>-macos-arm64.zip` and its `.sha256`:

```bash
tools/package_macos.sh
```

See `docs/MACOS_BUILD_PLAN.md`.

### Recording a play session

Local and playtest builds record every session, so a bug can be replayed.
Public releases have this off; players can turn on **Rascal Playtest
Diagnostics** in the launcher's mods.

1. Play. The corner display shows `REC` while recording.
2. Press L3 + R3 together at a bug to mark it and save a screenshot. With
   Analog Controls on, R3 also puts the camera back behind Rascal.
3. Quit normally. The session is in `saves/diagnostics/session-<timestamp>`
   in the game folder. Loading a save state starts a new session folder.

Replay it with the executable that recorded it, so keep a copy before
rebuilding:

```powershell
python build-debug/replay-diagnostics.py <session-dir> --exe build-debug/Rascal.exe --disc <disc.cue> --output <new-dir>
```

A session holds a copy of the memory cards, and is not deleted automatically.
See `psxrecomp/docs/PLAYTEST_DIAGNOSTICS.md`.

## Symbols

Progressive map: `symbols.toml` → `python3 tools/sync_symbols.py` →
`psx_symbols.h` (`PSX_FN_*`). See `psxrecomp/docs/SYMBOLS.md`.

## Framework pins

Submodule gitlinks (`psxrecomp`, optional `recomp-ui`, nested `recomp-net`)
are authoritative. `framework_pins.txt` is an optional scaffold snapshot;
release CI logs SHAs with `record_pins.sh` but builds whatever the gitlinks
resolve to. Bump submodules deliberately — do not float on `main`/`master`
in release CI.

## Credits

- [psxrecomp](https://github.com/mstan/psxrecomp) by mstan, the static
  recompilation framework this project is built on.
- [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui), the launcher
  and in-game UI.
- [OpenBIOS](psxrecomp/bios/OpenBIOS.LICENSE) (MIT), the bundled BIOS.
- _Add testers and contributors here._

Rascal is © 1998 Psygnosis / Traveller's Tales. This is an unofficial fan
project and is not affiliated with or endorsed by the rights holders.

<!-- retcomm-readme-raid -->
---

<p align="center">
  <sub><b>R.A.I.D. — Retro AI Development</b> · a Discord for AI-assisted retro reverse-engineering, decomp &amp; recomp</sub>
</p>

<p align="center">
  <a href="https://discord.gg/Ad9BwSzctP"><img src=".github/raid-discord.png" alt="Join the Retro AI Development (R.A.I.D.) Discord" width="200"></a>
</p>
<!-- /retcomm-readme-raid -->
