import QtQuick

// What the pointer is over in a chart: the number first, then what it belongs to.
Rectangle {
    id: root

    property bool shown: false
    property string value
    property string name
    property point at
    property Item space

    x: Math.max(0, Math.min((space?.width ?? 0) - width, at.x - width / 2))
    y: at.y - height - 8
    z: 10
    width: column.width + 22
    height: column.height + 14
    radius: 9
    color: Theme.popup
    border.color: Theme.line
    opacity: shown ? 1 : 0
    visible: opacity > 0

    Behavior on opacity {
        NumberAnimation {
            duration: 90
        }
    }

    Column {
        id: column

        x: 11
        y: 7

        Label {
            text: root.value
            font.pixelSize: 14
            font.weight: Font.DemiBold
            elide: Text.ElideNone
        }
        Label {
            text: root.name
            color: Theme.dim
            font.pixelSize: 12
            elide: Text.ElideNone
        }
    }
}
