import QtQuick
import Puls

Row {
    id: root

    required property Window window
    property bool compact: false // only the last one

    spacing: 6
    visible: !Settings.systemFrame && window.visibility !== Window.FullScreen

    IconButton {
        size: 32
        iconSize: 16
        icon: "minimize"
        tip: qsTr("Minimalizovat")
        visible: !root.compact
        onClicked: root.window.showMinimized()
    }
    IconButton {
        size: 32
        iconSize: 16
        icon: root.window.visibility === Window.Maximized ? "restore" : "maximize"
        tip: root.window.visibility === Window.Maximized ? qsTr("Obnovit") : qsTr("Maximalizovat")
        visible: !root.compact
        onClicked: root.window.visibility === Window.Maximized ? root.window.showNormal() : root.window.showMaximized()
    }
    IconButton {
        size: 32
        iconSize: 16
        filled: true
        icon: "close"
        tip: qsTr("Zavřít")
        onClicked: root.window.close()
    }
}
