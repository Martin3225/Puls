import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: root

    padding: 6
    margins: 8
    delegate: MenuEntry {
        visible: subMenu?.enabled ?? true
    }
    background: Rectangle {
        implicitWidth: 282
        color: Theme.popup
        radius: 14
        border.color: Theme.line
    }
    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: 110
        }
    }
    exit: Transition {
        NumberAnimation {
            property: "opacity"
            to: 0
            duration: 90
        }
    }

    component Line: MenuSeparator {
        height: visible ? implicitHeight : 0
        padding: 5
        contentItem: Rectangle {
            implicitHeight: 1
            color: Theme.line
        }
    }
}
