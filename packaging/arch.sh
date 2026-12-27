#!/bin/sh
# The part of build.sh that packs what was built for Arch Linux.
set -eu
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' /build/CMakeCache.txt)
root=/build/root
rm -rf "$root"
DESTDIR=$root cmake --install /build --strip
install -Dm644 -t "$root/usr/share/licenses/puls-player-bin" /src/LICENSE /src/docs/third-party.md
tar -C "$root" --sort=name --owner=0 --group=0 --numeric-owner --zstd -cf "/packages/puls-$version-arch-x86_64.tar.zst" usr
