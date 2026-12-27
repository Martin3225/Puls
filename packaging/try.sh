#!/bin/sh
# Installs a package into a clean container, starts Puls there on a screen that nobody sees and
# plays a song of every format. It needs podman, kwin_wayland, spectacle and ffmpeg, and makes no sound here:
#   packaging/try.sh <package or AppImage> <image, such as debian:trixie-slim> [folder for the results]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
package=$(realpath "$1")
image=$2
results=$(realpath -m "${3:-$here/../build/tries/$(echo "$image" | tr '/:' '__')}")
rm -rf "$results/seen" && mkdir -p "$results/music"
make_song() { # <file> <codec and its options>
    file=$results/music/$1
    shift
    [ -f "$file" ] || ffmpeg -v error -f lavfi -i "sine=frequency=330:duration=30" -f lavfi -i "gradients=size=600x600:duration=1:rate=1" \
        -map 0:a -metadata title="$(basename "$file")" -metadata artist=Test "$@" "$file"
}
make_song mp3.mp3 -map 1:v -c:v mjpeg -disposition:v attached_pic -c:a libmp3lame
make_song m4a.m4a -map 1:v -c:v mjpeg -disposition:v attached_pic -c:a aac
make_song flac.flac -c:a flac
make_song opus.opus -c:a libopus
make_song ogg.ogg -c:a libvorbis
make_song wav.wav -c:a pcm_s16le

run=$(mktemp -d)
trap 'rm -rf "$run"' EXIT
mkdir -m 700 "$run/runtime"
cat > "$run/session.sh" <<'S'
#!/bin/sh
# Everything of podman stays in the usual folder, only the screen comes from here.
screen=$XDG_RUNTIME_DIR/puls-try
env -u XDG_CONFIG_HOME -u XDG_CACHE_HOME -u XDG_DATA_HOME XDG_RUNTIME_DIR="$TRY_RUNTIME" DBUS_SESSION_BUS_ADDRESS="$TRY_BUS" podman run --rm --name "$TRY_NAME" --security-opt label=disable \
    -e PULS_CPUS="${PULS_CPUS:-0-$(($(nproc) / 2))}" -v "$TRY_CACHE-apt:/var/cache/apt" -v "$TRY_CACHE-dnf:/var/cache/libdnf5" -v "$TRY_CACHE-zypp:/var/cache/zypp" -v "$TRY_CACHE-pacman:/var/cache/pacman/pkg" \
    -v "$screen:/run/screen" -v "$TRY_PACKAGE:/package/$(basename "$TRY_PACKAGE"):ro" -v "$TRY_HERE:/packaging:ro" -v "$TRY_RESULTS:/results" \
    "$TRY_IMAGE" sh /packaging/try-inside.sh "/package/$(basename "$TRY_PACKAGE")" > "$TRY_RESULTS/log.txt" 2>&1 &
container=$!
while kill -0 $container 2>/dev/null; do
    if [ -f "$TRY_RESULTS/show" ]; then
        spectacle --background --nonotify --fullscreen --output "$TRY_RESULTS/$(cat "$TRY_RESULTS/show").png" >/dev/null 2>&1
        rm -f "$TRY_RESULTS/show"
    fi
    sleep 0.2
done
wait $container
echo $? > "$TRY_RESULTS/code"
S
chmod +x "$run/session.sh"
rm -f "$results/show" "$results/code"
export TRY_RUNTIME="$XDG_RUNTIME_DIR" TRY_BUS="${DBUS_SESSION_BUS_ADDRESS:-}" TRY_NAME="puls-try-$$" TRY_PACKAGE="$package" TRY_HERE="$here" TRY_RESULTS="$results" TRY_IMAGE="$image" TRY_CACHE="puls-try-$(echo "$image" | tr -c 'a-z0-9.\n' -)"
export XDG_RUNTIME_DIR="$run/runtime" XDG_CONFIG_HOME="$run/config" XDG_CACHE_HOME="$run/cache" XDG_DATA_HOME="$run/data"
export KWIN_SCREENSHOT_NO_PERMISSION_CHECKS=1 QT_NO_XDG_DESKTOP_PORTAL=1 QT_QPA_PLATFORM=wayland
unset WAYLAND_DISPLAY DISPLAY
dbus-run-session -- kwin_wayland --virtual --no-lockscreen --no-global-shortcuts --width 1280 --height 800 \
    --socket puls-try --exit-with-session "$run/session.sh" > "$results/screen.txt" 2>&1 || true
sed -n '/^== /p' "$results/log.txt"
[ "$(cat "$results/code" 2>/dev/null)" = 0 ] && echo "$image: works" || { echo "$image: FAILED, see $results/log.txt"; exit 1; }
