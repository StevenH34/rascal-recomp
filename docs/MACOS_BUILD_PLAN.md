# macOS build plan (Apple Silicon)

Status: planned, not started. Written 2026-12-23 against psxrecomp `b0e61973`
and recomp-ui `3f1d6f1`.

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

Not tested: compiling the generated game C, and launching anything. Both need
the disc dump.

## Problems found

| Problem | Fix |
|---|---|
| The build picks up Homebrew OpenSSL, FreeType and HarfBuzz, so it would not run on other Macs | Ignore Homebrew when configuring. Emoji in the launcher lose their colour. |
| Default `clang` may be Homebrew's, and default `python3` may be older than the 3.11 the tools need | Use Xcode's clang and `python3.11` explicitly |
| `package_title_release` supports only Windows and Linux | Use `psxrecomp/tools/package_release_macos.sh` |
| That script fails on macOS's Bash 3.2 (`unbound variable`) when `--doc`, `--data` or `--require-mod` is omitted | Always pass all three |
| It looks for license notices in `<repo>/runtime/licenses`, which this repo does not have | Stage `psxrecomp/runtime/licenses` and the player docs in a temporary folder and pass that as `--repo` |
| If the app name equals the binary name (`Rascal`), the launch script overwrites the game binary, and every gate still passes | Pass `--app-name "Rascal Recompiled"` and check the packaged binary |
| Saves and settings are written beside the executable, inside the `.app`. This breaks its signature, and they are lost when the app is replaced. | See step 3 |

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

### 3. Move player data out of the app

Store saves, settings and mod state in
`~/Library/Application Support/Rascal Recompiled/`.

At this pin the runtime finds its files from the folder of its launch path
(`argv[0]`), never the working directory. The packager's own launch script only
changes the working directory, so it does not solve this.

1. Try a launch script in this repo first. It would set up the data folder with
   links to the app's read-only files, then start the game through a path in
   that folder. This is untested; some code finds the executable in other ways.
2. If that fails, patch the framework. That means a fork or an upstream PR.

### 4. Add `tools/package_macos.sh`

One command that builds the public version, stages the notices and
`START_HERE.txt` with `@VERSION@` filled in, packages the app, re-signs it if
the launch script changed, and writes the zip and `.sha256`.

Checks on top of the framework's gates:

- The packaged `Rascal` is an arm64 Mach-O binary, not the launch script.
- Developer-channel mods are excluded, and Playtest Diagnostics is off.
- No disc data, retail BIOS or generated C is included.

### 5. Test the finished zip

- Unzip it as a downloaded (quarantined) app and launch it.
- Save to a memory card and a save state, quit, relaunch and load both.
- Replace the app with a fresh copy and confirm the saves survive.
- Confirm `codesign --verify --deep --strict` still passes after playing.
- If possible, repeat on a Mac without Homebrew or Xcode.

### 6. Update the docs

Cover macOS install, first launch, save location and build steps in `README.md`
and `START_HERE.txt`. Publishing a release is a separate, manual decision.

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
