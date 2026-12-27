import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import Puls

ScrollPage {
    id: root

    signal soundRequested

    FolderDialog {
        id: folderDialog

        title: qsTr("Music folder")
        currentFolder: "file://" + encodeURI(Settings.musicFolder)
        onAccepted: {
            const folder = decodeURIComponent(selectedFolder.toString().replace("file://", ""));
            Library.choose(folder);
            Settings.musicFolder = folder;
        }
    }

    ConfirmDialog {
        id: question

        title: qsTr("Delete the saved videos?")
        text: qsTr("This frees %1. Videos that are no longer on YouTube cannot be saved again.").arg(App.size(VideoStore.size))
        action: qsTr("Delete")
        onAccepted: VideoStore.clear()
    }

    Section {
        title: qsTr("Playback")

        SettingRow {
            title: qsTr("Crossfade")
            note: Settings.crossfade > 0 ? qsTr("The end of a song blends into the start of the next one for %1 s").arg(Settings.crossfade.toLocaleString(Qt.locale(), "f", Settings.crossfade % 1 ? 1 : 0))
                                         : qsTr("Off, songs follow each other without a gap")

            SeekBar {
                width: 200
                anchors.verticalCenter: parent.verticalCenter
                value: Settings.crossfade
                to: 12
                wheelStep: 0.5
                onPreviewChanged: {
                    if (dragging)
                        Settings.crossfade = Math.round(preview * 2) / 2;
                }
                onStepped: delta => Settings.crossfade = Math.max(0, Math.min(12, Settings.crossfade + delta))
            }
        }
        SettingRow {
            title: qsTr("Same loudness for all songs")
            note: qsTr("Loud recordings are turned down, quiet ones up. The files stay as they are.")

            Toggle {
                name: qsTr("Same loudness for all songs")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.levelling
                onToggled: checked => Settings.levelling = checked
            }
        }
        SettingRow {
            title: qsTr("Equalizer")
            note: Settings.equalizer ? qsTr("Profile %1").arg(SoundSettings.profileName) : qsTr("Off")

            PillButton {
                text: qsTr("Adjust the sound")
                onClicked: root.soundRequested()
            }
            Toggle {
                name: qsTr("Turn on the equalizer")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.equalizer
                onToggled: checked => Settings.equalizer = checked
            }
        }
    }
    Section {
        title: qsTr("Library")

        SettingRow {
            title: qsTr("Music folder")
            note: Settings.musicFolder || qsTr("Not chosen yet")

            PillButton {
                text: qsTr("Change")
                onClicked: folderDialog.open()
            }
        }
        SettingRow {
            title: qsTr("Sound analysis")
            note: Library.analysisTotal > 0 ? qsTr("%1 of %2 done").arg(Library.analysed).arg(Library.analysisTotal)
                                            : Library.unanalysed > 0 ? qsTr("Loudness, energy and tempo for the mixes. Missing for %Ln song(s).", "", Library.unanalysed)
                                                                     : qsTr("All songs are measured")

            PillButton {
                text: Library.analysisTotal > 0 ? qsTr("Stop") : qsTr("Measure all")
                enabled: Library.analysisTotal > 0 || Library.unanalysed > 0
                visible: !Settings.autoAnalysis
                onClicked: Library.analysisTotal > 0 ? Library.cancelAnalysis() : Library.analyseEverything()
            }
        }
        SettingRow {
            title: qsTr("Measure songs automatically")
            note: qsTr("New songs are measured as soon as they appear, in the background and at the lowest priority")

            Toggle {
                name: qsTr("Measure songs automatically")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.autoAnalysis
                onToggled: checked => Settings.autoAnalysis = checked
            }
        }
    }
    Section {
        title: qsTr("Downloads and video")

        SettingRow {
            title: qsTr("A folder for every playlist")
            note: qsTr("Every downloaded playlist gets a folder with its name")

            Toggle {
                name: qsTr("A folder for every playlist")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.splitPlaylists
                onToggled: checked => Settings.splitPlaylists = checked
            }
        }
        SettingRow {
            readonly property list<int> heights: [480, 720, 1080, 1440, 2160]

            title: qsTr("Highest video quality")
            note: qsTr("The sound always comes from the file on the disk")

            Choice {
                options: ["480p", "720p", "1080p", "1440p", "4K"]
                current: parent.parent.heights.indexOf(Settings.videoHeight)
                onChosen: index => Settings.videoHeight = parent.parent.heights[index]
            }
        }
        SettingRow {
            readonly property list<int> spaces: [0, 10, 50, -1]

            title: qsTr("Space for saved videos")
            note: qsTr("What you watch is saved and plays from the disk the next time. When the space runs out, the videos not seen for the longest time go first.")

            Choice {
                options: [qsTr("Off", "saving of videos"), "10 GB", "50 GB", qsTr("No limit")]
                current: parent.parent.spaces.indexOf(Settings.videoSpace)
                onChosen: index => Settings.videoSpace = parent.parent.spaces[index]
            }
        }
        SettingRow {
            title: qsTr("Saved videos")
            note: qsTr("%Ln video(s)", "", VideoStore.count) + "  ·  " + App.size(VideoStore.size)
            visible: VideoStore.count > 0

            PillButton {
                text: qsTr("Delete all")
                onClicked: question.open()
            }
        }
    }
    Section {
        title: qsTr("Appearance")

        SettingRow {
            readonly property list<string> languages: ["", "en", "cs"]

            title: qsTr("Language")
            note: qsTr("Takes effect the next time Puls starts")

            Choice {
                options: [qsTr("System"), "English", "Čeština"]
                current: parent.parent.languages.indexOf(Settings.language)
                onChosen: index => Settings.language = parent.parent.languages[index]
            }
        }
        SettingRow {
            title: qsTr("Colours")

            Choice {
                options: [qsTr("System"), qsTr("Light"), qsTr("Dark")]
                current: Settings.colours
                onChosen: index => Settings.colours = index
            }
        }
        SettingRow {
            title: qsTr("Random colours without a cover")
            note: qsTr("Every song without a cover has its own colours instead of the accent colour of the system")

            Toggle {
                name: qsTr("Random colours without a cover")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.randomColours
                onToggled: checked => Settings.randomColours = checked
            }
        }
        SettingRow {
            title: qsTr("Pulse with the beat")
            note: qsTr("The cover and the background react to the bass while the window is visible and music plays")

            Toggle {
                name: qsTr("Pulse with the beat")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.pulse
                onToggled: checked => Settings.pulse = checked
            }
        }
        SettingRow {
            title: qsTr("Still background")
            note: qsTr("The background does not move with the music, only the cover pulses")

            Toggle {
                name: qsTr("Still background")
                anchors.verticalCenter: parent.verticalCenter
                enabled: Settings.pulse
                checked: Settings.stillBackdrop || !Settings.pulse
                onToggled: checked => Settings.stillBackdrop = checked
            }
        }
        SettingRow {
            title: qsTr("Title bar from the system")
            note: qsTr("Uses the window frame of your desktop theme instead of its own buttons")

            Toggle {
                name: qsTr("Title bar from the system")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.systemFrame
                onToggled: checked => Settings.systemFrame = checked
            }
        }
        SettingRow {
            title: qsTr("Keep playing after the window is closed")
            note: qsTr("The player keeps running and is controlled from the panel")

            Toggle {
                name: qsTr("Keep playing after the window is closed")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.keepRunning
                onToggled: checked => Settings.keepRunning = checked
            }
        }
    }
    Section {
        title: qsTr("Keyboard shortcuts")

        ShortcutTable {}
    }
    Label {
        Layout.alignment: Qt.AlignHCenter
        text: qsTr("Puls %1").arg(App.version)
        color: Theme.faint
        font.pixelSize: 12
    }
}
