<div align="center">

<img src="data/puls.svg" width="96" alt="">

# Puls

**A calm, fast music player for Linux that moves with your music.**

C++20 · Qt 6 / QML · PipeWire · FFmpeg · GLSL

<img src="docs/images/main.webp" width="860" alt="The library as a list of songs with the playing song next to it">

</div>

The window takes its colours from the cover, which pulses with the bass. Press <kbd>F</kbd> and the music takes over:

<table>
<tr>
<td width="50%"><img src="docs/images/aura.webp" alt="Animation: the spectrum grows out of the edges of the cover"></td>
<td width="50%"><img src="docs/images/hole.webp" alt="Animation: a black hole whose disc is lit by the spectrum, with the spectrum as bars behind it"></td>
</tr>
<tr>
<td align="center">The spectrum around the cover</td>
<td align="center">A black hole lit by the music, with bars behind it</td>
</tr>
</table>

## What it does

<table>
<tr>
<td width="50%"><img src="docs/images/statistics.webp" alt="Statistics of a year with a chart of months"></td>
<td width="50%"><img src="docs/images/recap.webp" alt="First card of the yearly recap"></td>
</tr>
<tr>
<td><b>Statistics.</b> What you play, how much and when.</td>
<td><b>Yearly recap.</b> Your year in music, kept on your computer.</td>
</tr>
<tr>
<td><img src="docs/images/mixes.webp" alt="Mixes by chance, mood and habit"></td>
<td><img src="docs/images/equalizer.webp" alt="Equalizer with its real curve and effects"></td>
</tr>
<tr>
<td><b>Mixes.</b> By mood, by habit, by your own rules or by pure chance.</td>
<td><b>Equalizer and effects.</b> Turning it on and off keeps about the same loudness, so you hear the difference and not the volume.</td>
</tr>
</table>

- **Crossfade** of up to 12 seconds, or gapless to the sample
- **Phone sync** both ways over KDE Connect, which deletes nothing without asking
- **Videos** in place of the cover, for songs that link to one
- **Downloads** from a pasted link, with the cover and tags filled in
- **Playlist sync** from YouTube: what you add there appears in your library, at every start if you like
- **Tag editor** that never changes the date of a file

## Under the hood

<img src="docs/images/sound.svg" width="860" alt="The way of the sound: music file, FFmpeg in a decoding thread, lock-free ring buffer, mixer with the crossfade, equalizer and effects, PipeWire. The effects also feed the spectrum that the shaders draw.">

- **Nothing is drawn when nobody looks.** With the window hidden or the music paused, the visualisation stops completely.
- **Your files are safe.** Tags are written to a copy, which replaces the song only after its sound proves identical.
- **It is tested by real use.** I listen to my own music with it, and there are automatic tests too.

## Install

On Arch Linux, Puls is in the AUR as [puls-player-bin](https://aur.archlinux.org/packages/puls-player-bin), already built:

```bash
paru -S puls-player-bin
```

The package [puls](https://aur.archlinux.org/packages/puls) builds the same program on your computer. The package `puls-bin` is a different program.

Elsewhere, download the file for your system from the [latest release](https://github.com/Martin3225/Puls/releases/latest) and run the command in the folder where you saved it:

| System | File | Command |
| --- | --- | --- |
| Ubuntu 26.04 | `.deb` | `sudo apt install ./puls_*.deb` |
| Fedora 45 | `.fc45.x86_64.rpm` | `sudo dnf install ./puls-*.fc45.x86_64.rpm` |
| openSUSE Tumbleweed | `.suse.x86_64.rpm` | `sudo zypper install --allow-unsigned-rpm ./puls-*.suse.x86_64.rpm` |
| Debian 13, Ubuntu 24.04, Linux Mint 22 and others | `.AppImage` | `chmod +x Puls-*.AppImage && ./Puls-*.AppImage` |

The AppImage needs no installation. All files are for 64-bit Intel and AMD processors, and each was tried in a clean system of its kind.

Downloads and videos also need `yt-dlp` with `deno` or Node 22, phone sync needs `rsync` and KDE Connect. When `yt-dlp` is missing, the page Downloads shows the command that gets it on your system.

### Building from source

Puls is developed on Arch Linux with KDE Plasma. It needs Qt 6.10 or newer, KDE Frameworks 6, MpvQt, FFmpeg, PipeWire and TagLib:

```bash
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-declarative qt6-shadertools qt6-svg qt6-tools mpvqt kwindowsystem kdbusaddons kwayland ffmpeg pipewire taglib sqlite
git clone https://github.com/Martin3225/Puls.git && Puls/scripts/install.sh
```

The script installs only for you, into `~/.local`.

### Language and manual

Puls speaks English and Czech, whichever your system does, or as you choose in Settings. The [manual](docs/manual.md) has all the shortcuts and details, [also in Czech](docs/navod.md).

## How it was made

This is a hobby project built with AI. I decided what the player should do and how it should behave, and Claude Code wrote most of the code. It is inspired by the look of [Gapless](https://gitlab.gnome.org/neithern/g4music) and the features of [Namida](https://github.com/namidaco/namida), but shares no code with them.

The songs, artists and covers in the pictures are made up.

## License

[MIT](LICENSE). Two effects follow the work of others, see [third-party work](docs/third-party.md).
