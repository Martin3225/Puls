#!/bin/sh
# Builds, tests and packs Puls for another distribution, each in a container of its own (podman):
#   packaging/build.sh ubuntu26.04|fedora45|tumbleweed|arch|appimage
# The packages end up in build/packages; for Arch it is an archive that puls-player-bin in the AUR downloads. PULS_CPUS=13-15 keeps it on some of the processors.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
target=${1:?which one? ubuntu26.04, fedora45, tumbleweed, arch or appimage}
case "$target" in
    ubuntu*) kind=deb base=docker.io/library/ubuntu:${target#ubuntu} ;;
    fedora*) kind=fedora base=registry.fedoraproject.org/fedora:${target#fedora} ;;
    tumbleweed) kind=opensuse base=registry.opensuse.org/opensuse/tumbleweed ;;
    arch) kind=arch base=docker.io/library/archlinux:base-devel ;;
    appimage) kind=appimage base=docker.io/library/ubuntu:24.04 ;;
    *) echo "I do not know $target" >&2; exit 1 ;;
esac
image=localhost/puls-build:$target
podman image exists "$image" || podman build --build-arg BASE="$base" -t "$image" -f "$here/packaging/Containerfile.$kind" "$here/packaging"

work=$here/build/containers/$target
mkdir -p "$work" "$here/build/packages"
cpus=${PULS_CPUS:-0-$(($(nproc) / 2))}
# As an ordinary user: some tests check what happens when a file must not be written.
podman run --rm --userns=keep-id --security-opt label=disable \
    -v "$here:/src:ro" -v "$work:/build" -v "$here/build/packages:/packages" \
    -e HOME=/tmp/home -e LC_ALL=C.UTF-8 -e QT_QPA_PLATFORM=offscreen "$image" \
    taskset -c "$cpus" nice -n 19 sh -euc '
        mkdir -p "$HOME"
        case "$1" in appimage | arch) package=OFF ;; *) package=ON ;; esac
        if [ "$1" = arch ]; then
            . /etc/makepkg.conf # the flags every package of Arch is built with
            export CFLAGS CXXFLAGS LDFLAGS
            set -- "$1" -DCMAKE_SKIP_INSTALL_RPATH=ON
        fi
        cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr -DPULS_PACKAGE=$package -Wno-dev ${2:-}
        cmake --build /build -- -k 0
        ctest --test-dir /build --output-on-failure -j "$(nproc)"
        if [ "$1" = appimage ]; then
            sh /src/packaging/appimage.sh
        elif [ "$1" = arch ]; then
            sh /src/packaging/arch.sh
        else
            cd /build && rm -rf packages && cpack && cp packages/puls[-_]* /packages/
        fi' sh "$target"
