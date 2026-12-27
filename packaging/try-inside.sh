#!/bin/sh
# The part of try.sh that runs in the container.
set -eu
package=$1
. /etc/os-release
! command -v taskset >/dev/null || taskset -pc "$PULS_CPUS" $$ >/dev/null
export DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8

# What has been downloaded once waits in volumes for the next time (podman volume ls).
rm -f /etc/apt/apt.conf.d/docker-clean
[ ! -d /etc/apt/apt.conf.d ] || printf 'Binary::apt::APT::Keep-Downloaded-Packages "true";\nAPT::Keep-Downloaded-Packages "true";\nAPT::Sandbox::User "root";\n' > /etc/apt/apt.conf.d/99keep
[ ! -f /etc/dnf/dnf.conf ] || echo keepcache=True >> /etc/dnf/dnf.conf
! command -v zypper >/dev/null || zypper -q modifyrepo --keep-packages --all

# First only the package, so that a forgotten dependency shows. Then what every desktop has anyway.
case "$package" in
    *.deb) apt-get update -qq && apt-get install -y -qq --no-install-recommends "$package" >/dev/null ;;
    *.rpm) if command -v dnf >/dev/null; then dnf -yq install --setopt=install_weak_deps=False "$package" >/dev/null
        else zypper -q --non-interactive install --no-recommends --allow-unsigned-rpm "$package" >/dev/null; fi ;;
    *.pkg.tar.*) pacman -Syu --noconfirm --disable-sandbox >/dev/null && pacman -U --noconfirm --disable-sandbox "$package" >/dev/null ;;
esac
echo "== installed on $PRETTY_NAME"
case "$ID" in
    debian | ubuntu) [ "${package%.deb}" != "$package" ] || apt-get update -qq
        apt-get install -y -qq --no-install-recommends dbus dbus-user-session pipewire pipewire-bin wireplumber fonts-dejavu-core util-linux \
            libegl1 libgl1 libegl-mesa0 libgl1-mesa-dri libfontconfig1 libharfbuzz0b libxkbcommon0 >/dev/null ;;
    fedora) dnf -yq install --setopt=install_weak_deps=False dbus-daemon dbus-tools pipewire pipewire-utils wireplumber dejavu-sans-fonts util-linux \
        mesa-dri-drivers libglvnd-egl libglvnd-glx fontconfig harfbuzz libxkbcommon >/dev/null ;;
    arch) pacman -S --noconfirm --needed --disable-sandbox dbus wireplumber ttf-dejavu util-linux mesa >/dev/null ;;
    *) zypper -q --non-interactive install --no-recommends dbus-1-daemon dbus-1-tools pipewire pipewire-tools wireplumber dejavu-fonts util-linux \
        Mesa-dri Mesa-libEGL1 Mesa-libGL1 fontconfig libharfbuzz0 libxkbcommon0 >/dev/null ;;
esac
case "$package" in
    *.AppImage) cp "$package" /usr/local/bin/puls && chmod 755 /usr/local/bin/puls ;; # there is no FUSE in a container
esac

id tester >/dev/null 2>&1 || useradd -m tester
mkdir -p /run/tester /profile/config && printf '[General]\nmusicFolder=/results/music\n' > /profile/config/puls.conf
mkdir -p /etc/pipewire/pipewire.conf.d && cat > /etc/pipewire/pipewire.conf.d/nothing.conf <<'P'
context.objects = [ { factory = adapter args = { factory.name = support.null-audio-sink node.name = nothing media.class = Audio/Sink object.linger = true audio.position = [ FL FR ] } } ]
P
chown -R tester /run/tester /profile && chmod 700 /run/tester
# The screen belongs to the one who has started all this, and that is root in here.
chmod 666 /run/screen && chmod 777 /results
cat > /session.sh <<'S'
set -u
failed=0
say() { echo "== $*"; }
ask() { dbus-send --session --print-reply --dest=org.mpris.MediaPlayer2.puls /org/mpris/MediaPlayer2 org.freedesktop.DBus.Properties.Get string:org.mpris.MediaPlayer2.Player "string:$1" 2>&1; }
position() { ask Position | sed -n 's/.*int64 //p'; }
now() { echo $(($(date +%s%N) / 1000)); }
show() { echo "$1" > /results/show; n=0; while [ -f /results/show ] && [ $n -lt 40 ]; do sleep 0.2; n=$((n + 1)); done; }
pipewire > /tmp/pipewire.txt 2>&1 &
sleep 1
wireplumber > /tmp/wireplumber.txt 2>&1 &
sleep 2
puls > /tmp/puls.txt 2>&1 &
puls=$!
n=0; until ask PlaybackStatus | grep -q variant || [ $n -ge 40 ]; do sleep 0.5; n=$((n + 1)); done
kill -0 $puls 2>/dev/null && say "started after about $((n / 2)) s" || { say "did not start"; cat /tmp/puls.txt; exit 1; }
sleep 2
show window
for song in /results/music/*; do
    puls "$song"
    sleep 1.5
    before=$(position) from=$(now); sleep 1; after=$(position) to=$(now)
    off=$(((after - before) - (to - from))) # how much it went differently than the clock, in microseconds
    if ask Metadata | grep -q "$(basename "$song")" && [ "$after" -gt "$before" ] && [ ${off#-} -lt 300000 ]; then
        say "plays $(basename "$song")"
    else
        say "DOES NOT PLAY $(basename "$song"): $before -> $after in $((to - from))"; failed=1
    fi
done
if pw-cli ls Node 2>/dev/null | grep -qi 'node.name = "puls"\|application.name = "Puls"\|"Puls"'; then say "PipeWire sees it"; else say "PIPEWIRE DOES NOT SEE IT"; pw-cli ls Node; failed=1; fi
show playing
# An AppImage starts Puls as another process, so the bus has to say which one it is.
kill -TERM "$(dbus-send --session --print-reply --dest=org.freedesktop.DBus / org.freedesktop.DBus.GetConnectionUnixProcessID \
    string:org.mpris.MediaPlayer2.puls | sed -n 's/.*uint32 //p')"
wait $puls; code=$?
[ $code -eq 0 ] && say "ended well" || { say "ENDED WITH $code"; failed=1; }
echo "-- what Puls has said:"; cat /tmp/puls.txt
exit $failed
S
exec setpriv --reuid tester --regid "$(id -g tester)" --clear-groups env HOME=/home/tester XDG_RUNTIME_DIR=/run/tester PULS_HOME=/profile \
    WAYLAND_DISPLAY=/run/screen QT_QPA_PLATFORM=wayland APPIMAGE_EXTRACT_AND_RUN=1 dbus-run-session -- sh /session.sh
