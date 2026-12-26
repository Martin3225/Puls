# The packages .deb and .rpm, see packaging/build.sh. Libraries that Puls is linked with are found
# by the tools of the distribution; what has to be written here is what only runs with it.
cmake_host_system_information(RESULT PULS_DISTRO QUERY DISTRIB_ID)
cmake_host_system_information(RESULT PULS_DISTRO_VERSION QUERY DISTRIB_VERSION_ID)

set(CPACK_PACKAGE_NAME puls)
set(CPACK_PACKAGE_VENDOR "Martin Vacek")
set(CPACK_PACKAGE_CONTACT "Martin Vacek <Martin3225@users.noreply.github.com>")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/Martin3225/Puls")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Calm music player with crossfade, visualisations and statistics")
set(CPACK_PACKAGE_DESCRIPTION "Puls plays the music in your folders with crossfade, an equalizer and visualisations.
It keeps statistics of your listening on your computer and synchronises music with a phone.")
set(CPACK_PACKAGE_DIRECTORY ${CMAKE_BINARY_DIR}/packages)
set(CPACK_PACKAGING_INSTALL_PREFIX ${CMAKE_INSTALL_PREFIX})
set(CPACK_STRIP_FILES ON)

if(PULS_DISTRO STREQUAL "ubuntu")
    set(CPACK_GENERATOR DEB)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_RELEASE "1~ubuntu${PULS_DISTRO_VERSION}")
    set(CPACK_DEBIAN_PACKAGE_SECTION sound)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(PULS_DEPENDS hicolor-icon-theme qt6-wayland
        qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-dialogs qml6-module-qtquick-effects qml6-module-qtquick-layouts
        qml6-module-qtquick-shapes qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qtqml-workerscript)
    list(JOIN PULS_DEPENDS ", " CPACK_DEBIAN_PACKAGE_DEPENDS)
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "ffmpeg, kdeconnect, qt6-image-formats-plugins, rsync")
    set(CPACK_DEBIAN_PACKAGE_SUGGESTS "yt-dlp") # too old for YouTube there
    install(FILES ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR} RENAME copyright)
    install(FILES ${CMAKE_SOURCE_DIR}/docs/third-party.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
else()
    set(CPACK_GENERATOR RPM)
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(CPACK_RPM_PACKAGE_LICENSE MIT)
    set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
    # Folders that belong to other packages.
    set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/share/applications /usr/share/licenses /usr/share/icons /usr/share/icons/hicolor
        /usr/share/icons/hicolor/scalable /usr/share/icons/hicolor/scalable/apps)
    if(PULS_DISTRO STREQUAL "fedora")
        set(CPACK_RPM_PACKAGE_RELEASE "1.fc${PULS_DISTRO_VERSION}")
        set(CPACK_RPM_PACKAGE_REQUIRES "hicolor-icon-theme, qt6-qtwayland")
        set(CPACK_RPM_PACKAGE_RECOMMENDS "kde-connect, qt6-qtimageformats, rsync, yt-dlp")
    else()
        set(CPACK_RPM_PACKAGE_RELEASE "1.suse")
        set(CPACK_RPM_PACKAGE_REQUIRES "hicolor-icon-theme, qt6-declarative-imports, qt6-wayland")
        set(CPACK_RPM_PACKAGE_RECOMMENDS "kdeconnect-kde, qt6-imageformats, rsync, yt-dlp")
    endif()
    install(FILES ${CMAKE_SOURCE_DIR}/LICENSE ${CMAKE_SOURCE_DIR}/docs/third-party.md DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/puls)
endif()
include(CPack)
