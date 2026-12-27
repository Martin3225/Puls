cmake_minimum_required(VERSION 3.25)
project(puls VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()
option(PULS_SANITIZE "Sanitizers for the tests: thread or address" "")
option(PULS_PACKAGE "Prepare a .deb or .rpm, see packaging/build.sh" OFF)

find_package(Qt6 6.10 REQUIRED COMPONENTS Core Concurrent DBus Gui LinguistTools Network Qml Quick QuickControls2 ShaderTools Svg Test)
find_package(KF6DBusAddons REQUIRED)
find_package(KF6WindowSystem REQUIRED)
find_package(KWayland QUIET) # optional: nothing is drawn while another window covers the player
find_package(MpvQt REQUIRED)
qt_standard_project_setup(REQUIRES 6.10)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswresample)
pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(SQLITE REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib)

add_compile_options(-Wall -Wextra -Wno-missing-field-initializers)
if(PULS_SANITIZE)
    add_compile_options(-fsanitize=${PULS_SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${PULS_SANITIZE})
endif()

add_library(puls-audio STATIC
    src/audio/engine.cpp
    src/audio/ffmpegsource.cpp
    src/audio/mixer.cpp
    src/audio/pipewireoutput.cpp
    src/dsp/effects.cpp
    src/dsp/equalizer.cpp
)
target_include_directories(puls-audio PUBLIC src)
target_link_libraries(puls-audio PUBLIC PkgConfig::FFMPEG PkgConfig::PIPEWIRE)

add_library(puls-core STATIC
    src/core/database.cpp
    src/core/files.cpp
    src/core/library.cpp
    src/core/mixes.cpp
    src/core/moods.cpp
    src/core/player.cpp
    src/core/playqueue.cpp
    src/core/statistics.cpp
    src/core/sync.cpp src/core/sync.h
    src/core/tagio.cpp
    src/core/track.cpp
    src/core/trackmodel.cpp
    src/dsp/analysis.cpp
    src/dsp/fft.cpp
)
set_target_properties(puls-core PROPERTIES AUTOMOC ON)
target_link_libraries(puls-core PUBLIC puls-audio PkgConfig::SQLITE PkgConfig::TAGLIB Qt6::Core Qt6::Concurrent)

qt_extract_metatypes(puls-core)
target_precompile_headers(puls-core PRIVATE <QtCore> <QtConcurrent>)

file(GLOB PULS_QML_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS qml/*.qml)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_library(puls-app STATIC)
qt_add_qml_module(puls-app
    URI Puls
    VERSION 1.0
    NO_PLUGIN
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Puls
    SOURCES
        src/app/app.cpp src/app/app.h
        src/app/background.cpp src/app/background.h
        src/app/coverage.cpp src/app/coverage.h
        src/app/covers.cpp src/app/covers.h
        src/app/foreign.cpp src/app/foreign.h
        src/app/icons.cpp src/app/icons.h
        src/app/inhibition.cpp src/app/inhibition.h
        src/app/language.cpp src/app/language.h
        src/app/launch.cpp src/app/launch.h
        src/app/mpris.cpp src/app/mpris.h
        src/app/services.cpp src/app/services.h
        src/app/settings.cpp src/app/settings.h
        src/app/songlist.cpp src/app/songlist.h
        src/app/soundprofiles.cpp src/app/soundprofiles.h
        src/app/soundsettings.cpp src/app/soundsettings.h
        src/app/downloads.cpp src/app/downloads.h
        src/app/listening.cpp src/app/listening.h
        src/app/mixlist.cpp src/app/mixlist.h
        src/app/phonesync.cpp src/app/phonesync.h
        src/app/playlists.cpp src/app/playlists.h
        src/app/previews.cpp src/app/previews.h
        src/app/tagform.cpp src/app/tagform.h
        src/app/videolinks.cpp src/app/videolinks.h
        src/app/videostore.cpp src/app/videostore.h
        src/app/ytdlp.cpp src/app/ytdlp.h
        src/app/videoitem.cpp src/app/videoitem.h
        src/app/visualizer.cpp src/app/visualizer.h
    QML_FILES ${PULS_QML_FILES}
)
qt_add_shaders(puls-app "puls-shaders"
    PREFIX "/shaders"
    BASE shaders
    GLSL "300es,330"
    BATCHABLE
    FILES shaders/aura.frag shaders/backdrop.frag shaders/cut.frag shaders/gargantua.frag shaders/ministrip.frag shaders/quad.vert
)
target_include_directories(puls-app PUBLIC src/app)
target_compile_definitions(puls-app PUBLIC PULS_VERSION="${PROJECT_VERSION}")
target_link_libraries(puls-app PUBLIC puls-core Qt6::DBus Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg KF6::WindowSystem MpvQt::MpvQt)
target_precompile_headers(puls-app PRIVATE <QtCore> <QtQuick>)
if(TARGET Plasma::KWaylandClient)
    target_compile_definitions(puls-app PRIVATE PULS_KWAYLAND)
    target_link_libraries(puls-app PRIVATE Plasma::KWaylandClient)
endif()

qt_add_executable(puls src/app/main.cpp)
target_link_libraries(puls PRIVATE puls-app KF6::DBusAddons)
# After a change of texts: cmake --build build -t update_translations. The English file has only the plurals.
qt_add_translations(puls-app
    SOURCE_TARGETS puls-core puls-app puls
    TS_FILES i18n/puls_cs.ts
    PLURALS_TS_FILE i18n/puls_en.ts
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -locations none -no-obsolete
)
include(GNUInstallDirs)
install(TARGETS puls)
# The path has to be whole: by it KDE recognises the program that may see where windows are.
configure_file(data/puls.desktop.in puls.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/puls.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/puls.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(PULS_PACKAGE)
    include(packaging/packages.cmake)
endif()

enable_testing()
function(puls_test name)
    add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE ${ARGN} Qt6::Test)
    set_target_properties(${name} PROPERTIES AUTOMOC ON)
    add_test(NAME ${name} COMMAND ${name})
endfunction()
puls_test(tst_audio puls-audio)
puls_test(tst_player puls-core)
puls_test(tst_library puls-core)
puls_test(tst_mixes puls-core)
puls_test(tst_downloads puls-app)
puls_test(tst_videos puls-app)
puls_test(tst_sync puls-app)
puls_test(tst_covers puls-app)
puls_test(tst_sound puls-app)
puls_test(tst_language puls-app)

add_executable(tst_ui tests/tst_ui.cpp)
set_target_properties(tst_ui PROPERTIES AUTOMOC ON)
target_link_libraries(tst_ui PRIVATE puls-app Qt6::Test)
pkg_check_modules(EI IMPORTED_TARGET libei-1.0)
if(EI_FOUND)
    add_executable(mouse tests/mouse.cpp)
    target_link_libraries(mouse PRIVATE PkgConfig::EI Qt6::DBus)
endif()
