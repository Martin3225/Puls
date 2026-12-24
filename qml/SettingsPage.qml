import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import Puls

ScrollPage {
    id: root

    signal soundRequested

    FolderDialog {
        id: folderDialog

        title: qsTr("Složka s hudbou")
        currentFolder: "file://" + encodeURI(Settings.musicFolder)
        onAccepted: {
            const folder = decodeURIComponent(selectedFolder.toString().replace("file://", ""));
            Library.choose(folder);
            Settings.musicFolder = folder;
        }
    }

    Section {
        title: qsTr("Přehrávání")

        SettingRow {
            title: qsTr("Prolínání skladeb")
            note: Settings.crossfade > 0 ? qsTr("Konec skladby přejde do začátku další během %1 s").arg(Settings.crossfade.toLocaleString(Qt.locale("cs_CZ"), "f", Settings.crossfade % 1 ? 1 : 0))
                                         : qsTr("Vypnuté, skladby na sebe navazují bez mezery")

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
            title: qsTr("Stejná hlasitost všech skladeb")
            note: qsTr("Hlasité nahrávky se ztlumí, tiché zesílí. Soubory zůstanou beze změny.")

            Toggle {
                name: qsTr("Stejná hlasitost všech skladeb")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.levelling
                onToggled: checked => Settings.levelling = checked
            }
        }
        SettingRow {
            title: qsTr("Ekvalizér")
            note: Settings.equalizer ? qsTr("Profil %1, hudba hraje stejně nahlas jako bez něj").arg(SoundSettings.profileName) : qsTr("Vypnutý")

            PillButton {
                text: qsTr("Upravit zvuk")
                onClicked: root.soundRequested()
            }
            Toggle {
                name: qsTr("Zapnout ekvalizér")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.equalizer
                onToggled: checked => Settings.equalizer = checked
            }
        }
    }
    Section {
        title: qsTr("Knihovna")

        SettingRow {
            title: qsTr("Složka s hudbou")
            note: Settings.musicFolder || qsTr("Zatím není vybraná")

            PillButton {
                text: qsTr("Změnit")
                onClicked: folderDialog.open()
            }
        }
        SettingRow {
            title: qsTr("Rozbor zvuku")
            note: Library.analysisTotal > 0 ? qsTr("Hotovo %1 z %2").arg(Library.analysed).arg(Library.analysisTotal)
                                            : Library.unanalysed > 0 ? qsTr("Hlasitost, energie a tempo pro mixy. Chybí u %1.").arg(App.plural(Library.unanalysed, qsTr("skladby"), qsTr("skladeb"), qsTr("skladeb")))
                                                                     : qsTr("Všechny skladby jsou změřené")

            PillButton {
                text: Library.analysisTotal > 0 ? qsTr("Zastavit") : qsTr("Změřit všechny")
                enabled: Library.analysisTotal > 0 || Library.unanalysed > 0
                onClicked: Library.analysisTotal > 0 ? Library.cancelAnalysis() : Library.analyseEverything()
            }
        }
    }
    Section {
        title: qsTr("Stahování a video")

        SettingRow {
            title: qsTr("Playlisty do vlastní složky")
            note: qsTr("Každý stažený playlist dostane složku podle svého názvu")

            Toggle {
                name: qsTr("Playlisty do vlastní složky")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.splitPlaylists
                onToggled: checked => Settings.splitPlaylists = checked
            }
        }
        SettingRow {
            readonly property list<int> heights: [480, 720, 1080, 1440, 2160]

            title: qsTr("Nejvyšší kvalita videa")
            note: qsTr("Zvuk hraje vždycky ze souboru na disku")

            Choice {
                options: ["480p", "720p", "1080p", "1440p", "4K"]
                current: parent.parent.heights.indexOf(Settings.videoHeight)
                onChosen: index => Settings.videoHeight = parent.parent.heights[index]
            }
        }
    }
    Section {
        title: qsTr("Vzhled")

        SettingRow {
            title: qsTr("Barvy")

            Choice {
                options: [qsTr("Podle systému"), qsTr("Světlé"), qsTr("Tmavé")]
                current: Settings.colours
                onChosen: index => Settings.colours = index
            }
        }
        SettingRow {
            title: qsTr("Pulzování do rytmu")
            note: qsTr("Obal a pozadí reagují na basy, když je okno vidět a hudba hraje")

            Toggle {
                name: qsTr("Pulzování do rytmu")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.pulse
                onToggled: checked => Settings.pulse = checked
            }
        }
        SettingRow {
            title: qsTr("Statické pozadí")
            note: qsTr("Pozadí se do hudby nehýbe, pulzuje jen obal")

            Toggle {
                name: qsTr("Statické pozadí")
                anchors.verticalCenter: parent.verticalCenter
                enabled: Settings.pulse
                checked: Settings.stillBackdrop || !Settings.pulse
                onToggled: checked => Settings.stillBackdrop = checked
            }
        }
        SettingRow {
            title: qsTr("Záhlaví okna od systému")
            note: qsTr("Místo vlastních tlačítek použije rámeček podle motivu Plasmy")

            Toggle {
                name: qsTr("Záhlaví okna od systému")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.systemFrame
                onToggled: checked => Settings.systemFrame = checked
            }
        }
        SettingRow {
            title: qsTr("Hrát dál po zavření okna")
            note: qsTr("Přehrávač zůstane běžet a ovládá se z panelu nebo z Mi9Dash")

            Toggle {
                name: qsTr("Hrát dál po zavření okna")
                anchors.verticalCenter: parent.verticalCenter
                checked: Settings.keepRunning
                onToggled: checked => Settings.keepRunning = checked
            }
        }
    }
    Section {
        title: qsTr("Klávesové zkratky")

        GridLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            Layout.bottomMargin: 6
            columns: width > 520 ? 2 : 1
            columnSpacing: 28
            rowSpacing: 9

            Repeater {
                model: [[qsTr("Mezerník"), qsTr("Přehrát nebo pozastavit")], ["Ctrl + →  ←", qsTr("Další a předchozí skladba")], ["→  ←", qsTr("Posun o 5 sekund")],
                    ["Ctrl + ↑  ↓", qsTr("Hlasitost")], ["Ctrl + Shift + C", qsTr("Zkopírovat odkaz na YouTube")], ["Ctrl + V", qsTr("Stáhnout odkaz ze schránky")],
                    ["Ctrl + E", qsTr("Upravit metadata")], ["Ctrl + F", qsTr("Hledat")], ["F", qsTr("Vizualizace")], ["E", qsTr("Ekvalizér a efekty")], ["V", qsTr("Video k písničce")],
                    ["F11", qsTr("Celá obrazovka")], ["Ctrl + Q", qsTr("Ukončit")]]

                RowLayout {
                    id: shortcut

                    required property var modelData

                    Layout.fillWidth: true
                    Layout.preferredWidth: 100
                    spacing: 12

                    Label {
                        Layout.fillWidth: true
                        text: shortcut.modelData[1]
                    }
                    Label {
                        text: shortcut.modelData[0]
                        color: Theme.dim
                        font.pixelSize: 13
                    }
                }
            }
        }
    }
    Label {
        Layout.alignment: Qt.AlignHCenter
        text: qsTr("Puls %1").arg(App.version)
        color: Theme.faint
        font.pixelSize: 12
    }
}
