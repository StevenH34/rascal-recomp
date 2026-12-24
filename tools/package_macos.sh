#!/bin/bash
# Builds the public macOS release and writes
#   dist/RascalRecomp-v<VERSION>-macos-arm64.zip and its .sha256
# It publishes nothing.
#
#   tools/package_macos.sh [--skip-build] [--allow-dirty]
#
#   --skip-build   package the existing build-macos-public, if this script built it
#                  from the current commit
#   --allow-dirty  package with uncommitted changes; the zip is named -dirty
#
# Needs Xcode, CMake, Ninja, Python 3.11+ and the disc files in disc/.
# The packaging itself is psxrecomp/tools/package_release_macos.sh. This script
# adds what that one lacks: our launch script, all the notices, and more checks.
set -euo pipefail

APP_NAME="Rascal Recompiled"
BINARY="Rascal"
PACKAGE="RascalRecomp"
BUNDLE_ID="io.github.stevenh34.rascal-recompiled"
PRESET="macos-arm64-public"

ROOT="$(cd "$(dirname "$0")/.." && pwd -P)"
BUILD="$ROOT/build-macos-public"
DIST="$ROOT/dist"
FRAMEWORK="$ROOT/psxrecomp"
cd "$ROOT"

die() { echo "package_macos: ERROR: $*" >&2; exit 1; }
step() { printf '\n==== %s\n' "$*"; }

SKIP_BUILD=0
ALLOW_DIRTY=0
for arg in "$@"; do
    case "$arg" in
        --skip-build) SKIP_BUILD=1 ;;
        --allow-dirty) ALLOW_DIRTY=1 ;;
        -h|--help) sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $arg" ;;
    esac
done

[ "$(uname -sm)" = "Darwin arm64" ] || die "run this on an Apple Silicon Mac."
[ -f "$FRAMEWORK/tools/package_release_macos.sh" ] && [ -f recomp-ui/LICENSE ] ||
    die "submodules are missing. Run: git submodule update --init --recursive"

VERSION="$(tr -d '[:space:]' < VERSION)"
LABEL="v$VERSION"
COMMIT="$(git rev-parse HEAD)"
TREE=clean
if [ -n "$(git status --porcelain)" ] || [ -n "$(git submodule status --recursive | grep '^[+U]' || true)" ]; then
    [ "$ALLOW_DIRTY" = 1 ] ||
        die "there are uncommitted changes. Commit them, or pass --allow-dirty for a test package."
    LABEL="$LABEL-dirty"
    TREE=dirty
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/rascal-package.XXXXXX")"
trap 'rm -rf "${WORK:?}"' EXIT

# The framework's tools call plain python3, which may be too old (tomllib is 3.11+).
PYTHON=""
for candidate in python3 python3.14 python3.13 python3.12 python3.11; do
    if command -v "$candidate" >/dev/null && "$candidate" -c 'import tomllib' 2>/dev/null; then
        PYTHON="$(command -v "$candidate")"
        break
    fi
done
[ -n "$PYTHON" ] || die "Python 3.11 or newer is needed."
mkdir "$WORK/bin"
printf '#!/bin/sh\nexec "%s" "$@"\n' "$PYTHON" > "$WORK/bin/python3"
chmod +x "$WORK/bin/python3"
export PATH="$WORK/bin:$PATH"

# What the build was made from: commit, clean or dirty, and the binary's SHA-256.
# --skip-build needs it, because the version alone does not identify a build.
STAMP="$BUILD/package_source.txt"
binary_sha() { shasum -a 256 "$BUILD/$BINARY" | cut -d ' ' -f 1; }

# ---- build -------------------------------------------------------------------
if [ "$SKIP_BUILD" = 0 ]; then
    rm -f "$STAMP"
    step "Regenerating the game C"
    [ -f disc/SLUS_005.42 ] || die "disc/SLUS_005.42 is missing. Run the generate step in README.md first."
    [ -d build-recompiler ] ||
        cmake -S "$FRAMEWORK/recompiler" -B build-recompiler -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build-recompiler --target psxrecomp-game
    build-recompiler/psxrecomp-game --config game.toml > "$WORK/generate.log" 2>&1 ||
        { tail -20 "$WORK/generate.log" >&2; die "the recompiler failed."; }

    step "Building $LABEL (public)"
    cmake --preset "$PRESET"
    cmake --build --preset "$PRESET"
    printf '%s %s %s\n' "$COMMIT" "$TREE" "$(binary_sha)" > "$STAMP"
fi

[ -f "$BUILD/$BINARY" ] || die "no build in $BUILD. Run without --skip-build."
for setting in PSX_RELEASE_CHANNEL:STRING=public PSXRECOMP_REQUIRE_GAME_C:BOOL=ON PSX_DEBUG_TOOLS:BOOL=OFF; do
    grep -qx "$setting" "$BUILD/CMakeCache.txt" || die "$BUILD is not a public build ($setting expected)."
done
[ "$(tr -d '[:space:]' < "$BUILD/psx_game_version.txt")" = "$VERSION" ] ||
    die "$BUILD was built for another version. Run without --skip-build."
if [ "$SKIP_BUILD" = 1 ]; then
    BUILT="$(cat "$STAMP" 2>/dev/null || true)"
    if [ "$BUILT" != "$COMMIT clean $(binary_sha)" ]; then
        [ "$ALLOW_DIRTY" = 1 ] ||
            die "$BUILD was not built from a clean checkout of this commit. Run without --skip-build, or pass --allow-dirty for a test package."
        LABEL="v$VERSION-dirty"
    fi
fi

# ---- package -----------------------------------------------------------------
step "Packaging"
# The framework's packager takes docs and notices from one folder, laid out like
# its own repository. Build that folder here rather than adding it to this one.
INPUT="$WORK/input"
NOTICES="$INPUT/runtime/licenses"
mkdir -p "$NOTICES"
cp "$FRAMEWORK"/runtime/licenses/* "$NOTICES/"
# launch.sh needs this one by name: it marks the player's data folder.
cp "$FRAMEWORK/LICENSE" "$NOTICES/psxrecomp-LICENSE"
cp "$FRAMEWORK/THIRD_PARTY_ATTRIBUTION.md" "$NOTICES/psxrecomp-THIRD_PARTY_ATTRIBUTION.md"
cp recomp-ui/LICENSE "$NOTICES/recomp-ui-LICENSE"
cp game.toml game_options.toml README.md LICENSE "$INPUT/"
grep -q '@VERSION@' packaging/release/START_HERE.txt || die "START_HERE.txt has no @VERSION@."
sed "s/@VERSION@/$VERSION/g" packaging/release/START_HERE.txt > "$INPUT/START_HERE.txt"

# Only the mods the build staged. Running the build in place adds the developer's
# own files beside them, such as textures dumped from the game.
mkdir "$WORK/mods"
cp -a "$BUILD/mods/bundled" "$BUILD/mods/README.md" "$WORK/mods/"

# --doc, --data and --require-mod must all be given: the packager fails on
# macOS's Bash 3.2 without them. --no-zip, because the app still changes below.
bash "$FRAMEWORK/tools/package_release_macos.sh" \
    --repo "$INPUT" --build "$BUILD" --out "$WORK/out" \
    --bin "$BINARY" --app-name "$APP_NAME" --package "$PACKAGE" \
    --bundle-id "$BUNDLE_ID" --version "v$VERSION" \
    --game-config game.toml --data game_options.toml --doc START_HERE.txt \
    --mods-src "$WORK/mods" --exclude-dev-mods \
    --require-mod rascal.enhancement.analog-controls/1.0.0/manifest.toml \
    --require-mod rascal.enhancement.skip-splash/1.0.0/manifest.toml \
    --no-zip

STAGE="$WORK/out/stage/$PACKAGE-macos-arm64"
APP="$STAGE/$APP_NAME.app"
RESOURCES="$APP/Contents/Resources"
[ -d "$APP" ] || die "the packager did not write $APP."

cp packaging/macos/launch.sh "$APP/Contents/MacOS/$APP_NAME"
chmod 755 "$APP/Contents/MacOS/$APP_NAME"
for kind in fonts img; do
    cp "recomp-ui/assets/common/$kind/NOTICE.md" "$RESOURCES/assets/$kind/NOTICE.md"
done
cp packaging/macos/AppIcon.icns "$RESOURCES/AppIcon.icns"
plutil -insert CFBundleIconFile -string AppIcon "$APP/Contents/Info.plist"
# The game would replace the Dock icon with this one, which has no margin and
# looks too big on a Mac. Without it, the app's own icon stays.
rm "$RESOURCES/assets/psxrecomp.png"
# Saves are in Application Support, so an empty saves folder would mislead.
rmdir "$STAGE/saves"

/usr/bin/xattr -cr "$APP"
codesign --force --sign - "$APP"

# ---- checks ------------------------------------------------------------------
step "Checking"
GAME="$APP/Contents/MacOS/$BINARY"
[ "$(lipo -archs "$GAME" 2>/dev/null)" = arm64 ] || die "$BINARY is not an arm64 program."
otool -l "$GAME" | grep -q 'minos 11\.0$' || die "$BINARY does not target macOS 11.0."
cmp -s packaging/macos/launch.sh "$APP/Contents/MacOS/$APP_NAME" || die "wrong launch script in the app."
[ "$(plutil -extract CFBundleExecutable raw "$APP/Contents/Info.plist")" = "$APP_NAME" ] ||
    die "the app does not start with our launch script."
[ "$(plutil -extract CFBundleIconFile raw "$APP/Contents/Info.plist")" = AppIcon ] &&
    cmp -s packaging/macos/AppIcon.icns "$RESOURCES/AppIcon.icns" || die "the app has no icon."
[ "$(ls -A "$STAGE" | sort | tr '\n' '|')" = "$(printf '%s\n' LICENSE README.md START_HERE.txt licenses "$APP_NAME.app" | sort | tr '\n' '|')" ] ||
    die "unexpected files beside the app: $(ls -A "$STAGE" | tr '\n' ' ')"

[ "$(ls -A "$RESOURCES/mods" | sort | tr '\n' '|')" = "$(printf '%s\n' README.md bundled | sort | tr '\n' '|')" ] ||
    die "unexpected files in the app's mods folder: $(ls -A "$RESOURCES/mods" | tr '\n' ' ')"

# The same content rules as the Windows and Linux packages: no disc data, retail
# BIOS, source, player files or developer mods, and Playtest Diagnostics off.
"$PYTHON" -B - "$FRAMEWORK/tools" "$RESOURCES" <<'PY'
import sys
from pathlib import Path
from types import SimpleNamespace as NS
sys.path.insert(0, sys.argv[1])
import package_title_release as release
resources = Path(sys.argv[2])
try:
    # The last argument is the program's name; here it only has to exist.
    release.payload_gates(resources, 'macos', 'game.toml')
    release.check_diagnostics(
        NS(channel='public', config=NS(diagnostics={'package_id': 'rascal.diagnostics'})), resources)
    for manifest in (resources / 'mods/bundled').glob('*/*/manifest.toml'):
        data = release.tomllib.loads(release.read_text(manifest))
        if 'developer' in [data.get('channel')] + [f.get('channel') for f in data.get('feature', [])]:
            release.fail('developer mod in package: %s' % manifest.parent)
except release.PackagingError as error:
    sys.exit('package_macos: ERROR: %s' % error)
PY

# ---- archive -----------------------------------------------------------------
step "Writing the zip"
mkdir -p "$DIST"
ZIP="$DIST/$PACKAGE-$LABEL-macos-arm64.zip"
# ditto keeps the links and the signature. Check them in the unpacked zip, which
# is what players get, before the zip goes to dist/.
ditto -c -k --norsrc --keepParent "$STAGE" "$WORK/package.zip"
mkdir "$WORK/unpacked"
ditto -x -k "$WORK/package.zip" "$WORK/unpacked"
codesign --verify --deep --strict "$WORK/unpacked/$PACKAGE-macos-arm64/$APP_NAME.app" ||
    die "the signature does not survive zipping."
mv -f "$WORK/package.zip" "$ZIP"
(cd "$DIST" && shasum -a 256 "$(basename "$ZIP")" > "$(basename "$ZIP").sha256")

echo "Wrote $ZIP"
cat "$ZIP.sha256"
