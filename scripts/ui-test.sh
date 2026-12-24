#!/bin/sh
# Runs a program (by default the interface test) on a screen of its own that nobody sees, with an
# empty profile and without sound: scripts/ui-test.sh <music folder> [program [arguments]]
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
music=$1
shift
[ $# -gt 0 ] || set -- "$here/build/tst_ui"
run=$(mktemp -d)
trap 'rm -rf "$run"' EXIT
mkdir -m 700 "$run/runtime" "$run/data"
export PULS_HOME="${PULS_HOME:-$run/profile}" PULS_AUDIO_OUTPUT=null PULS_TEST_MUSIC="$music"
export XDG_DATA_HOME="$run/data" # with a trash of its own
export XDG_RUNTIME_DIR="$run/runtime" QT_QPA_PLATFORM=wayland
unset WAYLAND_DISPLAY DISPLAY
export QT_NO_XDG_DESKTOP_PORTAL=1 GIO_USE_VFS=local GTK_USE_PORTAL=0
# Everything talks to a private message bus, so that the desktop does not notice a second player.
exec dbus-run-session -- kwin_wayland --virtual --no-lockscreen --no-global-shortcuts \
    --width "${PULS_WIDTH:-1600}" --height "${PULS_HEIGHT:-1000}" --scale "${PULS_SCALE:-1.25}" \
    --socket puls-test --exit-with-session "$*"
