#!/bin/bash
# Launch script of the macOS app (Contents/MacOS/Rascal Recompiled).
#
# Keeps everything the game writes in
#   ~/Library/Application Support/Rascal Recompiled
# so the signed .app is never modified and saves survive replacing it.
#
# The runtime finds its files from the folder of argv[0], without resolving
# symlinks. So the game is started from inside the bundle, but with an argv[0]
# in the data folder, which holds links to the app's read-only files. Starting
# it through a link instead would make macOS lose track of the app bundle, which
# the launcher needs to find its fonts and images.
set -u

APP_NAME="Rascal Recompiled"
BINARY="Rascal"

MACOS_DIR="$(cd "$(dirname "$0")" && pwd -P)"
RESOURCES="$(cd "$MACOS_DIR/../Resources" && pwd -P)"
DATA="$HOME/Library/Application Support/$APP_NAME"

fail() {
    echo "$APP_NAME: $1" >&2
    /usr/bin/osascript - "$APP_NAME could not start" "$1" >/dev/null 2>&1 <<'APPLESCRIPT'
on run argv
    display alert (item 1 of argv) message (item 2 of argv) as critical
end run
APPLESCRIPT
    exit 1
}

# link <name in Resources> <name in the data folder>
# Redone on every launch: the app may have moved, and macOS runs a downloaded
# app from a random temporary path until it is moved out of its folder.
link() {
    local source="$RESOURCES/$1" target="$DATA/$2"
    [ -e "$source" ] || fail "The app is incomplete: $1 is missing. Download it again."
    if [ -e "$target" ] && [ ! -L "$target" ]; then
        fail "Move or rename this item, then try again: $target"
    fi
    ln -sfn "$source" "$target" || fail "Could not write to $DATA"
}

mkdir -p "$DATA/mods" || fail "Could not create $DATA"

link bios bios
link assets assets
link game_options.toml game_options.toml
# Only the bundled mods are read-only. Installed mods, texture packs and
# state.toml are the player's, and sit beside this link.
link mods/bundled mods/bundled

# licenses/psxrecomp-LICENSE beside game.toml marks the data folder as the game's
# root. Without it the runtime looks in the parent folders for a .git or
# .gitignore, and would put the saves of a player who has ~/.gitignore in ~/saves.
[ -f "$RESOURCES/licenses/psxrecomp-LICENSE" ] ||
    fail "The app is incomplete: psxrecomp-LICENSE is missing. Download it again."
link licenses licenses

# A copy, because the runtime edits this file. The player's own choices are in
# settings.toml, so taking the app's version every time loses nothing.
{ cp -X "$RESOURCES/game.toml" "$DATA/game.toml.new" &&
    chmod u+w "$DATA/game.toml.new" &&
    mv -f "$DATA/game.toml.new" "$DATA/game.toml"; } ||
    fail "Could not write to $DATA"

# Crash and session reports go to the working directory.
cd "$DATA" || fail "Could not open $DATA"

# The launcher finds the real executable, not argv[0], when it saves the disc path.
# codegen_setup.c reads this to keep those files out of the signed app.
export RASCAL_DATA_DIR="$DATA"

export SDL_JOYSTICK_HIDAPI_STEAM=1
exec -a "$DATA/$BINARY" "$MACOS_DIR/$BINARY" "$@"
