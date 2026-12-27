#!/bin/bash
# Checks that a package from the AUR still works with what Arch Linux has today. It changes the system,
# so it belongs into a container; .github/workflows/aur.yml runs it regularly:
#   packaging/check-aur.sh <package in the AUR, or a folder with a PKGBUILD> [testing]
# With "testing" it takes the packages that Arch is only going to release.
set -euo pipefail
package=${1:?which package?}
[ "$(id -u)" = 0 ] && [ -f /etc/arch-release ] || { echo "This is for root in a container with Arch Linux." >&2; exit 1; }

sed -i 's/^\[options\]/&\nDisableSandbox/' /etc/pacman.conf # it does not work in a container
if [ "${2:-}" = testing ]; then
    sed -i '/^#\[\(core\|extra\)-testing\]/,+1s/^#//' /etc/pacman.conf
    grep -q '^\[extra-testing\]' /etc/pacman.conf
fi
pacman -Syu --noconfirm --needed base-devel git sudo ffmpeg ttf-dejavu >/dev/null

useradd -m builder
echo 'builder ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/builder
work=/home/builder/package
if [ -d "$package" ]; then cp -r "$package" $work; else git clone -q "https://aur.archlinux.org/$package.git" $work; fi
[ -f $work/PKGBUILD ] || { echo "$package is not in the AUR." >&2; exit 1; }
chown -R builder $work
sudo -u builder sh -ec "cd $work && makepkg --syncdeps --install --noconfirm"
pacman -Q ffmpeg mpvqt qt6-base taglib

echo "== libraries"
missing=$(ldd -r /usr/bin/puls 2>&1 | grep -E 'not found|undefined symbol' || true)
[ -z "$missing" ] || { echo "$missing"; exit 1; }

echo "== start"
cat > /tmp/start.sh <<'S'
set -eu
home=$(mktemp -d)
mkdir -p "$home/music" "$home/config"
printf '[General]\nmusicFolder=%s/music\n' "$home" > "$home/config/puls.conf"
ffmpeg -v error -f lavfi -i sine=duration=60 "$home/music/song.flac"
export PULS_HOME=$home PULS_AUDIO_OUTPUT=null QT_QPA_PLATFORM=offscreen
ask() { dbus-send --session --print-reply --dest=org.mpris.MediaPlayer2.puls /org/mpris/MediaPlayer2 \
    org.freedesktop.DBus.Properties.Get string:org.mpris.MediaPlayer2.Player "string:$1" 2>/dev/null; }
position() { ask Position | sed -n 's/.*int64 //p'; }
puls > "$home/log" 2>&1 &
puls=$!
fail() { echo "$1"; cat "$home/log"; exit 1; }
for _ in $(seq 60); do ask PlaybackStatus >/dev/null && break; sleep 0.5; done
kill -0 $puls 2>/dev/null && ask PlaybackStatus >/dev/null || fail "Puls did not start."
puls "$home/music/song.flac"
sleep 3; before=$(position); sleep 2; after=$(position)
[ "${after:-0}" -gt "${before:-0}" ] || fail "The song does not play: ${before:-nothing} -> ${after:-nothing}"
kill -TERM $puls
wait $puls || fail "Puls ended with an error."
S
sudo -u builder dbus-run-session -- sh /tmp/start.sh
echo "== $package works"
