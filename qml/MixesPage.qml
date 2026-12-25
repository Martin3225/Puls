import QtQuick
import QtQuick.Layouts
import Puls

// Random playlists: ready-made ones and those by the user's own rules.
Item {
    id: root

    required property SongMenu menu
    readonly property bool opened: detail.active
    readonly property SongsPage inside: detail.item as SongsPage

    function open(key: string) {
        detail.key = key;
        detail.active = true;
        MixList.fill(key, inside.songs);
    }
    function close() {
        detail.active = false;
    }

    Binding {
        target: MixList
        property: "active"
        value: root.visible && !root.opened && App.visible
    }

    ScrollPage {
        anchors.fill: parent
        maximumWidth: 1400
        visible: !root.opened

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 72
            radius: 16
            color: Theme.card
            visible: Library.unanalysed > 0

            Label {
                x: 18
                y: 15
                width: parent.width - measure.width - 56
                text: Library.analysisTotal > 0 ? qsTr("Measuring the sound: %1 of %2").arg(Library.analysed).arg(Library.analysisTotal)
                                                : qsTr("Mixes by mood need to know the sound of the songs")
                font.weight: Font.Medium
            }
            Label {
                x: 18
                y: 38
                width: parent.width - measure.width - 56
                text: Library.analysisTotal > 0 ? qsTr("It runs quietly in the background, you can go on using the player")
                                                : qsTr("%Ln song(s) left to measure. Once is enough, it runs at the lowest priority.", "", Library.unanalysed)
                color: Theme.dim
                font.pixelSize: 13
            }
            PillButton {
                id: measure

                anchors.right: parent.right
                anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                text: Library.analysisTotal > 0 ? qsTr("Stop") : qsTr("Measure")
                visible: !Settings.autoAnalysis || Library.analysisTotal === 0
                onClicked: Library.analysisTotal > 0 ? Library.cancelAnalysis() : Library.analyseEverything()
            }
        }

        Repeater {
            model: MixList.groups

            ColumnLayout {
                id: group

                required property string modelData

                Layout.fillWidth: true
                spacing: 2

                RowLayout {
                    Layout.leftMargin: 10

                    Label {
                        text: group.modelData
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                }
                Flow {
                    id: flow

                    readonly property int columns: Math.max(2, Math.round(width / 216))

                    Layout.fillWidth: true

                    Repeater {
                        model: MixGroup {
                            group: group.modelData
                        }

                        MixTile {
                            width: Math.floor(flow.width / flow.columns)
                            onOpened: root.open(key)
                            onEditRequested: editor.edit(key)
                        }
                    }
                }
            }
        }
        PillButton {
            Layout.leftMargin: 10
            text: qsTr("New mix by rules")
            icon: "plus"
            onClicked: editor.edit("")
        }
    }
    Loader {
        id: detail

        property string key

        anchors.fill: parent
        active: false
        sourceComponent: SongsPage {
            menu: root.menu
            heading: MixList.nameOf(detail.key)
            scope: SongList.Fixed
            sortable: false
            mix: true
            renewable: !MixList.isFixed(detail.key)
            onBack: root.close()
            onRenewRequested: MixList.fill(detail.key, songs)
        }
    }
    MixEditor {
        id: editor
    }
}
