# macOS build plan (Apple Silicon)

Status: all steps done, except trying the zip on a Mac without Homebrew or Xcode
(step 5). Written 2026-12-23 against psxrecomp `b0e61973` and recomp-ui `3f1d6f1`.

Goal: a self-contained `Rascal Recompiled.app`, shipped as a zip with a
`.sha256`, that runs on Macs without Homebrew or developer tools.

## What has been tested

Trial builds in a scratch copy, on an arm64 Mac running macOS 27.2.1 with
Xcode's Apple Clang 21:

- The recompiler tools (`psxrecomp-game`, `psxrecomp-bios`) build.
- The runtime configures, compiles and links in about 35 seconds, **without**
  the generated game C.
- `rascal_controls_test` passes.
- With Homebrew ignored, the binary links only system libraries and contains
  no build-machine paths.

Those trials came before the steps below, which cover building and playing the full
game. Their results are recorded under each step.

## Problems found

| Problem | Fix |
|---|---|
| The build picks up Homebrew OpenSSL, FreeType and HarfBuzz, so it would not run on other Macs | Ignore Homebrew when configuring. Emoji in the launcher lose their colour. |
| Default `clang` may be Homebrew's, and default `python3` may be older than the 3.11 the tools need | Use Xcode's clang and `python3.11` explicitly |
| `package_title_release` supports only Windows and Linux | Use `psxrecomp/tools/package_release_macos.sh` |
| That script fails on macOS's Bash 3.2 (`unbound variable`) when `--doc`, `--data` or `--require-mod` is omitted | Always pass all three |
| It looks for license notices in `<repo>/runtime/licenses`, which this repo does not have | Stage `psxrecomp/runtime/licenses` and the player docs in a temporary folder and pass that as `--repo` |
| If the app name equals the binary name (`Rascal`), the launch script overwrites the game binary, and every gate still passes | Pass `--app-name "Rascal Recompiled"` and check the packaged binary |
| Saves and settings are written beside the executable, inside the `.app`. This breaks its signature, and they are lost when the app is replaced. | Fixed by the launch script in step 3 |

## Steps

### 1. Set up the build

- Run `git submodule update --init --recursive`, keeping the current pins.
- Add a `macos-arm64` preset to a new `CMakePresets.json`.

Settings used in the trial build:

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
export CC="$(xcrun -f clang)" CXX="$(xcrun -f clang++)"
export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"
export PKG_CONFIG_LIBDIR=/nonexistent   # hide Homebrew's pkg-config files

cmake -S . -B build-macos -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  -DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON \
  "-DCMAKE_IGNORE_PREFIX_PATH=/opt/homebrew;/usr/local" \
  "-DCMAKE_C_FLAGS=-ffile-prefix-map=$PWD=." \
  "-DCMAKE_CXX_FLAGS=-ffile-prefix-map=$PWD=." \
  -DPSXRECOMP_BIOS_STEMS=OpenBIOS \
  -DPSX_DEBUG_TOOLS=OFF \
  -DPSX_RELEASE_CHANNEL=playtest
cmake --build build-macos --target psx-runtime
```

Disabling the SDL3 package lookup makes the framework download its pinned SDL3
and link it statically. Public releases use `-DPSX_RELEASE_CHANNEL=public`, and
should add `-DPSXRECOMP_REQUIRE_GAME_C=ON` so a build without the game C fails.

### 2. Get the game running

This is the biggest unknown, so it comes before packaging.

- Put `Rascal (USA).cue` and its 10 track files in `disc/` (gitignored).
- Build the recompiler tools, generate the game C, then build the runtime.
- Check boot, intro video, menus, gameplay, audio, controller, Analog Controls
  and Skip Splash.

Done. Played by hand on 2026-12-23 in the clean public v0.2.0 build (`69cb4c9`), with
an 8BitDo Pro 2:

| Check | Result |
|---|---|
| Boot, title screen and menus | Passed |
| Skip Splash (Start skips a splash screen) | Passed |
| Intro video, with sound in time | Passed |
| Music and sound effects in the game | Passed |
| Controller: jump, fire, pause, D-pad in menus | Passed |
| Analog Controls: both sticks, R3, and D-pad, L2 and R2 off while walking | Passed |

This was a short session, not a full playthrough.

### 3. Move player data out of the app

Store saves, settings and mod state in
`~/Library/Application Support/Rascal Recompiled/`.

Done with a launch script, `packaging/macos/launch.sh`. The framework is not
patched.

At this pin the runtime finds its files from the folder of its launch path
(`argv[0]`), never the working directory, and does not resolve links. The
packager's own launch script only changes the working directory, so it does not
solve this. Ours starts the game inside the app with an `argv[0]` in the data
folder, which holds:

- Links to the app's `bios`, `assets`, `mods/bundled`, `licenses` and
  `game_options.toml`, redone on every launch because the app can move.
- A fresh copy of `game.toml` on every launch, because the runtime edits it.
- Everything the game writes: saves, settings, mod state, installed mods,
  texture packs and reports.

`licenses/psxrecomp-LICENSE` must be in the app. Without it the runtime looks in
parent folders for a `.git` or `.gitignore`, so a player with `~/.gitignore`
would get their saves in `~/saves`. The script refuses to start if it is missing.

The launcher is an exception: it finds the real executable, so it would also save the
disc and BIOS paths inside the app and break its signature. The script sets
`RASCAL_DATA_DIR`, and `codegen_setup.c` then saves them only in the data folder.

Tested on a playtest build packaged by hand, with a temporary home folder:

- The game runs headless, and the launcher opens with its fonts and images.
- Nothing in the app changes, and `codesign --verify --deep --strict` passes.
- Memory cards and mod state survive replacing the app at a new path.

Saving was tested on the debug build, packaged the same way, because only it can
be controlled without a visible window:

- A memory card save made at the game's save machine, and a save state, both load
  after a relaunch and after replacing the app at a new path.
- The app is unchanged and its signature valid after saving and loading.

The save machine is in the house (level 2, room 8). The test jumped to that room
by changing the game's memory, then used the game's own save and load screens.

Not tested yet: saving in the public build, the save state menu itself, and a
downloaded (quarantined) app. These are in step 5.

### 4. Add `tools/package_macos.sh`

Done. One command, which publishes nothing:

```sh
tools/package_macos.sh
```

It regenerates the game C, builds the public version with the
`macos-arm64-public` preset, packages the app with our launch script and all the
notices, re-signs it, and writes `dist/RascalRecomp-v<VERSION>-macos-arm64.zip`
and its `.sha256`. It needs a clean tree. With `--allow-dirty` it makes a test zip
named `-dirty`. `--skip-build` packages the existing build, but only if this script made
it from a clean checkout of the current commit; otherwise it needs `--allow-dirty`.

Checks on top of the framework's gates:

- The packaged `Rascal` is an arm64 program for macOS 11.0, and the app starts
  with our launch script.
- The Windows and Linux packages' content rules: no disc data, retail BIOS,
  source or player files, no developer mods, and Playtest Diagnostics off.
- Only the mods staged by the build are packaged, not texture packs or dumps left by
  running it in place.
- The signature is valid after unpacking the finished zip.

The app identifier is `io.github.stevenh34.rascal-recompiled`. Keep it once
released, because macOS ties permissions to it.

Tested with a `-dirty` zip: it unpacks with a valid signature, contains no
build-machine paths, runs the game headless and opens the launcher. Planted source
code, a playtest build and Diagnostics turned on were each refused.

The app icon is `packaging/macos/AppIcon.icns`, the project's controller mark in Mac
proportions. The script leaves out `assets/psxrecomp.png`, because the game would
replace the Dock icon with it while running.

### 5. Test the finished zip

Done except for a second Mac, with the uncommitted (`-dirty`) v0.2.0 zip and temporary home folders.

| Check | Result |
|---|---|
| Unpacked by Archive Utility from a zip marked as a download: quarantine carries over, signature valid | Passed |
| macOS blocks the first launch and nothing runs | Passed |
| Getting past the block with **Open Anyway**; the launcher opens and the instructions match | Passed (done by hand) |
| Save to a memory card, quit, relaunch, load | Passed |
| Save a state from the F7 menu, quit, relaunch, load | Passed |
| Both load after replacing the app with a fresh copy at a new path | Passed |
| `codesign --verify --deep --strict` after playing | Passed |
| A Mac without Homebrew or Xcode | Not tested |

Saving was tested in the public build with real key presses, on a copy without the
quarantine mark. To reach the save machine quickly, the test started from a save state
made by the debug build.

A quarantined app that has not been moved runs from a random read-only path (macOS app
translocation). `launch.sh` refreshes its links at every launch, so this works: the approved
app ran that way, opened its launcher and wrote its settings to Application Support.
Because it was opened where it was unpacked, moving it to Applications first, as the
README says, has not been tested with a quarantined copy.

### 6. Update the docs

Done. `README.md` and `START_HERE.txt` cover macOS install, first launch, save
location and updating, and the README covers building and packaging. Both ship in
every platform's zip, so they describe all platforms.

The first launch steps are written from how macOS treats apps that are not
notarized. Check them against the real thing in step 5.

When the macOS build is released, update the Status section of the README, which
says it is still in testing. Publishing a release is a separate, manual decision.

## Decisions assumed

- **Apple Silicon only.** Intel can come later. The build targets macOS 11+,
  but only 27.2 is available for testing.
- **Ad-hoc signing, no notarization.** Notarization needs a Developer ID
  certificate. Without it, players must approve the app in Privacy & Security
  on first launch.
- **Keep the current framework pin.** Upstream is 1,428 commits ahead. Take
  specific macOS fixes only if their bugs show up here.

## Done when

- The zip installs and plays on Apple Silicon with only the user's own disc.
- Saves and settings survive a relaunch and an app update.
- The signature is still valid after playing.
- One documented command reproduces the zip.
