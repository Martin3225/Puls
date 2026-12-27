# Puls: the manual

What exactly Puls does, its keys and notes for development. For a short introduction with pictures see the [README](../README.md). [Česky](navod.md)

Puls speaks English and Czech by the language of your system. You can fix one of them in Settings under Appearance.

## Installation

On Arch Linux from the AUR, for example with `paru -S puls-player-bin`; the package `puls` builds the same program on your computer. For other distributions there are packages and an AppImage, see the [README](../README.md#install). From the source:

```bash
scripts/install.sh
```

Builds the player and installs it only for you, into `~/.local`. `scripts/install.sh --remove` takes it away again; statistics and settings stay.

Downloads and videos need `yt-dlp` and `deno` or Node 22, synchronisation needs `rsync` and KDE Connect. On Arch Linux:

```bash
sudo pacman -S --needed yt-dlp deno rsync kdeconnect
```

Elsewhere the page Downloads shows the right command when `yt-dlp` is missing. Debian and Ubuntu have both too old for YouTube, so there they come straight from their authors into `~/.local/bin`, and `yt-dlp -U` and `deno upgrade` update them.

The AppImage has everything inside except for PipeWire and the graphics drivers. Unlike the packages, it goes on drawing under a window that covers it and decodes videos on the processor.

## What it does

- **Playback:** crossfade of 0 to 12 s, no gaps between songs, the same loudness for all songs, a queue in exactly the order in which it will play.
- **Files from elsewhere:** open music from the file manager (Open with…), drop it on the window or run `puls file`, even with a whole folder. It plays at once and the queue goes on after it. What is outside of the music folder is not written anywhere: neither into the library nor into the statistics.
- **Equalizer and effects:** off after the installation; turn them on with the key E, with the icon opposite the volume or in Settings. A middle click on the icon turns the equalizer on and off; while it is on, the wheel over the icon goes through the profiles. Sliders that you have moved and not saved stay as they are. There are ready profiles and your own, each with a curve of what it really does to the sound. Then there are stereo width, room reverberation, headphones like speakers and night listening. The preamp sets itself: it turns the music down by as many decibels as the curve has at its highest point, and it does not move while the music plays. When you turn the equalizer off, Puls lowers the volume so that the music does not jump up without the preamp, and raises it again when you turn it on. How much that is, is estimated for ordinary music, so a song may differ a little.
- **Look:** the window takes its colours from the cover of the song. Songs without a cover have the accent colour of the system, or each its own when you turn on random colours in Settings under Appearance. The cover pulses with the bass; the background stays still, unless you turn that off in the same place.
- **Library:** folders work as playlists. Songs are sorted by the time of the last change of the file, newest first, unless you choose otherwise. Ctrl+F shows the search and Esc closes it. Sorting and the choice between a list and covers are in the menu on the right of the tabs.
- **Video:** songs with a link to YouTube in their metadata, or at least with the address of a thumbnail, can show the video in the place of the cover: with the key V or from the menu under the right button on the cover, which turns it off again, too. A click enlarges it to the whole window. The sound always comes from the file on the disk. After 20 seconds Puls saves the video and the one of the next song, so that they play from the disk the next time, without the internet and even when they are no longer on YouTube. They may take up 10 GB; when that runs out, the ones not seen for the longest time are deleted. The limit is in Settings, where saving can be turned off, too. A higher quality is saved anew the next time you watch the video, a lower one changes nothing about what is saved.
- **Downloads:** paste a link to a video or a playlist (Ctrl+V anywhere in the window). It saves an m4a with the whole thumbnail, title, artist, description and link. What is already in the library is skipped: Puls knows it by the link, and if there is none, by the title and the length.
- **Synced playlists:** add a link to a playlist on the page Downloads and choose where its songs belong. Whatever is added to it on YouTube is then downloaded with one click, or at every start if you turn that on. It goes one way only: Puls deletes nothing when a song leaves the playlist, and a song that you have deleted does not come back. The playlist has to be public or unlisted, because Puls does not sign in anywhere. Live streams are left out.
- **Statistics:** they count from the first start. A song counts as played after half of it or four minutes.
- **Mixes:** completely random, by mood, by listening, and by your own rules. Moods need the songs to be measured; you start that yourself, or let Puls do it for every new song in Settings under Library.
- **Phone:** synchronisation both ways over KDE Connect and rsync. First it shows what is going to happen, and it deletes nothing until you choose and confirm it. When a song has changed on both sides, it asks which version is right. When the sides keep songs in different folders, you choose whose arrangement is right and the other side follows it. What is only on one side can be deleted instead of copied. Every choice can be made for all songs at once, or with a click just for one. The music can be in the internal storage or on a memory card. The folder is named after the one in the computer (`Music/My songs`) until you enter another one, and when it is missing in the phone, Puls creates it if you ask for it.

## Rules guarded by tests

- Editing metadata, downloading and synchronising do not change the modification time of existing files.
- The player never renames or moves files by itself. Only synchronisation repeats a move of yours on the other side.
- Metadata is written into a copy. It replaces the original file only after its sound proves the same to the last byte.
- What synchronisation replaces in the computer, or deletes at your wish, goes to the trash. A phone has no trash, so it always asks before deleting there.
- With the equalizer and effects off, not a single bit of the sound changes. With them on, nothing clicks and the output never exceeds the full scale.
- When the window is not visible or no music plays, nothing is drawn or computed. In KDE this holds for a window covered by another one too, such as a full-screen game, but the player has to be installed for that.

## Keys

| Key | What it does |
| --- | --- |
| Space | play, pause |
| Ctrl+→, Ctrl+← | next, previous song |
| →, ← | move by 5 s |
| Ctrl+Shift+C | copy the link to YouTube |
| Ctrl+V | download the link from the clipboard |
| Ctrl+E | edit metadata |
| Ctrl+F | search |
| Ctrl+Tab, Ctrl+Shift+Tab | next, previous tab |
| Ctrl+1 to Ctrl+9 | one of the tabs |
| arrows, Tab, Page Up, Page Down, Home, End | choose a song, a folder, an artist or a mix, in the search too |
| Enter | play or open what is chosen |
| Ctrl+Enter | play the chosen song next |
| Menu, Shift+F10 | menu of the chosen song |
| Ctrl+D | add to favourites or remove; the chosen song or the one that plays |
| Delete, Alt+↑, Alt+↓ | in the queue: remove, move the chosen song |
| Ctrl+L | go to the song that plays |
| S, R | shuffle, repeat |
| Ctrl+↑, Ctrl+↓, wheel over the volume icon | volume |
| E | equalizer and effects |
| middle click, wheel over the equalizer icon | equalizer on and off, previous and next profile |
| right click on a song or on the cover | menu of the song |
| F, V, F11 | visualisation, video, full screen |
| Esc | back |
| Ctrl+, | settings |
| F1, ? | all the shortcuts |
| Ctrl+Q | quit |

## What is where

| Place | Contents |
| --- | --- |
| `~/.config/puls/puls.conf` | settings |
| `~/.local/share/puls/puls.db` | statistics, ratings, moods, mixes, synced playlists (SQLite) |
| `~/.local/share/puls/videos` | saved videos, can be deleted at any time |
| `~/.cache/puls` | small covers, can be deleted at any time |

## For development

C++20 and Qt 6/QML. The sound goes its own way: FFmpeg → mixer → PipeWire. Video is drawn by libmpv, metadata is read and written by TagLib.

| Folder | Contents |
| --- | --- |
| `src/audio` | decoding, crossfade, output |
| `src/dsp` | equalizer, effects, loudness, tempo, spectrum |
| `src/core` | database, library, metadata, queue, mixes, statistics, comparison with the phone |
| `src/app` | connection with the window and with other programs |
| `qml`, `shaders` | appearance |
| `i18n` | translations; the texts in the code are English, after changing them run `cmake --build build -t update_translations` |
| `tests` | tests; `scripts/ui-test.sh <music folder>` drives the real window on a hidden screen, with the library `libei` also with a real mouse |

```bash
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build
```

Packages for other distributions are built, tested and tried in containers, which takes `podman`, and KWin, Spectacle and FFmpeg for the trying:

```bash
packaging/build.sh ubuntu26.04    # or fedora45, tumbleweed, arch, appimage; the result is in build/packages
packaging/try.sh build/packages/puls_1.1.0-1~ubuntu26.04_amd64.deb ubuntu:26.04
```

The second script installs the package into a clean system, starts Puls there on a hidden screen, plays a song of every format and leaves pictures of the window in `build/tries`.

Whether the packages in the AUR still work with the present Arch Linux is checked on GitHub every day, and once a week `puls` is built from the source there (`.github/workflows/aur.yml`).

`PULS_HOME=/some/folder` starts the player with a separate profile and `PULS_AUDIO_OUTPUT=null` without sound.
