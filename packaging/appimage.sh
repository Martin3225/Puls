#!/bin/sh
# Makes an AppImage out of a finished build. Runs in the container, see build.sh.
set -eu
app=/build/AppDir
version=$(sed -n 's/^project(puls VERSION \([0-9.]*\).*/\1/p' /src/CMakeLists.txt)
rm -rf "$app"
DESTDIR=$app cmake --install /build --strip >/dev/null
sed -i 's|/usr/bin/puls|puls|' "$app/usr/share/applications/puls.desktop" # it is not installed anywhere

# The licenses of all that is built here, and where its source code is. Those of the Ubuntu packages come by themselves.
licenses=$app/usr/share/licenses
install -Dm644 -t "$licenses/puls" /src/LICENSE /src/docs/third-party.md /src/packaging/appimage-sources.txt
install -Dm644 -t "$licenses/qt" /usr/share/common-licenses/LGPL-3 /usr/share/common-licenses/GPL-3 "$QT"/sbom/*[0-9].spdx # and all that is in Qt
install -Dm644 -t "$licenses/icu" /licenses/icu/LICENSE
for archive in /deps/*; do
    name=${archive#/deps/?-}
    name=${name%%.tar*}
    mkdir "$licenses/$name"
    tar -xf "$archive" -C "$licenses/$name" --strip-components=1 --wildcards --no-wildcards-match-slash '*/COPYING*' '*/LICENSE*' '*/Copyright' 2>/dev/null || true # not everyone has all of these
    [ -n "$(ls "$licenses/$name")" ] || { echo "there is no license in $archive" >&2; exit 1; }
done

# Plugins that nothing is linked with and linuxdeploy does not find: windows in Wayland, their frames
# in GNOME, drawing by the graphics card and the shadow of the window in Plasma.
plugins=$app/usr/plugins
for plugin in "$QT"/plugins/wayland-shell-integration/libxdg-shell.so "$QT"/plugins/wayland-decoration-client/*.so \
    "$QT"/plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so /usr/local/lib/plugins/kf6/kwindowsystem/*.so; do
    install -Dm755 "$plugin" "$plugins/${plugin#*/plugins/}"
done

export QMAKE="$QT/bin/qmake" QML_SOURCES_PATHS=/src/qml LD_LIBRARY_PATH="$QT/lib:/usr/local/lib"
export EXTRA_PLATFORM_PLUGINS=libqwayland.so
system=/usr/lib/x86_64-linux-gnu
/opt/tools/linuxdeploy-x86_64.AppImage --appdir "$app" --plugin qt \
    --desktop-file "$app/usr/share/applications/puls.desktop" --icon-file /src/data/puls.svg \
    --deploy-deps-only "$plugins/kf6/kwindowsystem" --deploy-deps-only "$plugins/wayland-shell-integration" \
    --deploy-deps-only "$plugins/wayland-decoration-client" --deploy-deps-only "$plugins/wayland-graphics-integration-client" \
    --library $system/libfribidi.so.0 --library $system/libcom_err.so.2 --library $system/libgpg-error.so.0 # it would leave these to the system
cp /src/packaging/appimage-start.sh "$app/apprun-hooks/linuxdeploy-plugin-qt-hook.sh" # instead of its own
/opt/tools/appimagetool-x86_64.AppImage --no-appstream --runtime-file /opt/tools/runtime-x86_64 "$app" "/packages/Puls-$version-x86_64.AppImage"
