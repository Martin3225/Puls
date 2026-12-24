#!/bin/sh
# Builds Puls and installs it for the current user only:
#   scripts/install.sh             into ~/.local
#   scripts/install.sh --remove    takes it away again; music, settings and statistics stay
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
prefix="${PREFIX:-$HOME/.local}"

if [ "${1:-}" = "--remove" ]; then
    rm -f "$prefix/bin/puls" "$prefix/share/applications/puls.desktop" "$prefix/share/icons/hicolor/scalable/apps/puls.svg"
    echo "Puls is uninstalled. Statistics and settings stay in ~/.local/share/puls and ~/.config/puls."
    exit 0
fi

missing=""
for program in cmake ninja g++ pkg-config; do
    command -v "$program" >/dev/null || missing="$missing $program"
done
if [ -n "$missing" ]; then
    echo "Missing:$missing" >&2
    echo "Install it with: sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-declarative qt6-shadertools qt6-svg qt6-tools mpvqt kwindowsystem kdbusaddons kwayland ffmpeg pipewire taglib sqlite" >&2
    exit 1
fi

# Half of the processor at the lowest priority, so that the computer stays usable meanwhile.
jobs=$(( ($(nproc) + 1) / 2 ))
cmake -S "$here" -B "$here/build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$prefix" >/dev/null
nice -n 19 cmake --build "$here/build" --target puls -j "$jobs"
cmake --install "$here/build" --strip >/dev/null
command -v update-desktop-database >/dev/null && update-desktop-database -q "$prefix/share/applications" || true
# Only an existing cache is refreshed: a new one would hide icons that other programs add later.
if [ -f "$prefix/share/icons/hicolor/icon-theme.cache" ] && command -v gtk-update-icon-cache >/dev/null; then
    gtk-update-icon-cache -qtf "$prefix/share/icons/hicolor" 2>/dev/null || true
fi
echo "Done. Puls is in the menu of applications, or start it with: $prefix/bin/puls"
