import QtQuick
import Puls

// Covers or rows, and the order of the songs.
IconButton {
    id: root

    property bool sortable: true
    readonly property alias choosing: menu.visible

    icon: "sort"
    tip: choosing ? "" : qsTr("Zobrazení a řazení")
    onClicked: menu.popup(root, width - menu.width, height + 4)

    DropMenu {
        id: menu

        MenuEntry {
            text: qsTr("Obaly")
            iconName: "grid"
            chosen: Settings.grid
            onTriggered: Settings.grid = true
        }
        MenuEntry {
            text: qsTr("Seznam")
            iconName: "list"
            chosen: !Settings.grid
            onTriggered: Settings.grid = false
        }
        DropMenu.Line {
            visible: root.sortable
        }
        Repeater {
            model: !root.sortable ? [] : [qsTr("Datum souboru"), qsTr("Název"), qsTr("Interpret"), qsTr("Délka"), qsTr("Počet přehrání"),
                qsTr("Naposledy přehrané"), qsTr("Hodnocení")]

            MenuEntry {
                required property int index
                required property string modelData

                text: modelData
                chosen: Settings.sort === index
                onTriggered: {
                    Settings.ascending = index === SongList.ByTitle || index === SongList.ByArtist;
                    Settings.sort = index;
                }
            }
        }
        DropMenu.Line {
            visible: root.sortable
        }
        MenuEntry {
            visible: root.sortable
            text: qsTr("Obrátit pořadí")
            iconName: Settings.ascending ? "up" : "down"
            onTriggered: Settings.ascending = !Settings.ascending
        }
    }
}
