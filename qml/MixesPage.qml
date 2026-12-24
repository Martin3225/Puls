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
                text: Library.analysisTotal > 0 ? qsTr("Měřím zvuk: %1 z %2").arg(Library.analysed).arg(Library.analysisTotal)
                                                : qsTr("Mixy podle nálady potřebují znát zvuk skladeb")
                font.weight: Font.Medium
            }
            Label {
                x: 18
                y: 38
                width: parent.width - measure.width - 56
                text: Library.analysisTotal > 0 ? qsTr("Běží potichu na pozadí, přehrávač můžeš normálně používat")
                                                : qsTr("Zbývá změřit %1. Stačí jednou, běží to s nejnižší prioritou.").arg(App.plural(Library.unanalysed, qsTr("skladbu"),
                                                                                                                                         qsTr("skladby"), qsTr("skladeb")))
                color: Theme.dim
                font.pixelSize: 13
            }
            PillButton {
                id: measure

                anchors.right: parent.right
                anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                text: Library.analysisTotal > 0 ? qsTr("Zastavit") : qsTr("Změřit")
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
            text: qsTr("Nový mix podle pravidel")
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
