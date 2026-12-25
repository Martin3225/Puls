import QtQuick
import Puls

// The folders of the library to choose from.
DropMenu {
    id: root

    property string current
    property bool offersOwn: false // a new folder with the name of a playlist
    property bool own: false // is chosen
    property var folders: []

    signal chosen(string folder)
    signal ownChosen

    onAboutToShow: folders = Downloads.folders()

    MenuEntry {
        text: qsTr("A folder with its name")
        iconName: root.own ? "check" : "plus"
        visible: root.offersOwn
        onTriggered: root.ownChosen()
    }
    Repeater {
        model: root.folders

        MenuEntry {
            required property string modelData

            text: modelData || qsTr("Main folder")
            iconName: modelData === root.current && !root.own ? "check" : "folder"
            onTriggered: root.chosen(modelData)
        }
    }
}
