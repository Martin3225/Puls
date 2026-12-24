import QtQuick
import QtQuick.Controls.Basic

ScrollBar {
    id: root

    property real inset: 0 // what covers the top of the list

    minimumSize: 0.06
    padding: 3
    topPadding: 3 + inset
    policy: size < 1 ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
    contentItem: Rectangle {
        implicitWidth: root.hovered || root.pressed ? 8 : 4
        radius: width / 2
        color: Theme.text
        opacity: root.pressed ? 0.5 : root.hovered ? 0.38 : root.active ? 0.25 : 0.12

        Behavior on opacity {
            NumberAnimation {
                duration: Theme.quick
            }
        }
    }
}
