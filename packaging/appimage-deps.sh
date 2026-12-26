#!/bin/sh
# Builds the libraries of the AppImage one after another into /usr/local. Runs while its container
# is being made, see Containerfile.appimage.
set -eu
for archive in /deps/*; do
    rm -rf /tmp/dep && mkdir /tmp/dep && cd /tmp/dep
    tar -xf "$archive" --strip-components=1
    case "$archive" in
        *wayland-protocols.tar.xz) [ -f meson.build ] && options="-Dtests=false" || options="" ;;
        # Only what plays files and YouTube. The sound of a video is never used, so no sound systems either.
        *mpv.tar.gz) options="-Dauto_features=disabled -Dplain-gl=enabled -Dcplayer=false -Dlibmpv=true -Dgpl=false -Dbuild-date=false" ;;
        *ffmpeg*)
            ./configure --prefix=/usr/local --enable-shared --disable-static --disable-autodetect --disable-programs --disable-doc --disable-debug \
                --disable-avdevice --disable-encoders --disable-muxers --disable-filters --enable-filter=aformat,anull,aresample,format,null,scale \
                --enable-version3 --enable-openssl --enable-libdav1d --enable-libsoxr --enable-zlib
            make -j 3
            make install
            continue ;;
        *) options="" ;;
    esac
    if [ -f meson.build ] && [ ! -f CMakeLists.txt ]; then
        meson setup build --prefix=/usr/local --libdir=lib --buildtype=release $options
        meson install -C build
    else
        cmake -S . -B build -G Ninja -Wno-dev -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local -DCMAKE_INSTALL_LIBDIR=lib \
            -DBUILD_TESTING=OFF -DBUILD_SHARED_LIBS=ON -DBUILD_PYTHON_BINDINGS=OFF -DKWINDOWSYSTEM_QML=OFF
        cmake --build build -j 3
        cmake --install build
    fi
done
ldconfig
rm -rf /tmp/dep
