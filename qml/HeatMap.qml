import QtQuick
import Puls

// At which hours of the week music was playing. The stronger the colour, the longer.
Item {
    id: root

    required property Statistics source
    property color ink: Theme.accent
    property int hovered: -1
    readonly property real inset: 30
    readonly property real cell: (width - inset) / 24
    readonly property real row: Math.min(24, Math.max(14, cell))
    readonly property var names: [qsTr("Mon"), qsTr("Tue"), qsTr("Wed"), qsTr("Thu"), qsTr("Fri"), qsTr("Sat"), qsTr("Sun")]

    implicitHeight: row * 7 + 24
    Accessible.role: Accessible.Chart
    Accessible.name: source.busiest

    Repeater {
        model: 7

        Label {
            required property int index

            y: (index + 0.5) * root.row - height / 2
            text: root.names[index]
            color: Theme.dim
            font.pixelSize: 11
        }
    }
    Repeater {
        model: root.source.hours

        Rectangle {
            required property int index
            required property double modelData

            x: root.inset + (index % 24) * root.cell + 1
            y: Math.floor(index / 24) * root.row + 1
            width: root.cell - 2
            height: root.row - 2
            radius: 4
            color: modelData > 0 ? root.ink : Theme.text
            opacity: modelData > 0 ? 0.18 + 0.82 * modelData : 0.06
            border.width: root.hovered === index ? 2 : 0
            border.color: Theme.text
        }
    }
    Repeater {
        model: [0, 6, 12, 18]

        Label {
            required property int modelData

            x: root.inset + modelData * root.cell + 1
            y: root.row * 7 + 6
            text: qsTr("%1 h").arg(modelData)
            color: Theme.dim
            font.pixelSize: 11
        }
    }
    MouseArea {
        x: root.inset
        width: parent.width - x
        height: root.row * 7
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
        onPositionChanged: event => root.hovered = Math.max(0, Math.min(6, Math.floor(event.y / root.row))) * 24
                           + Math.max(0, Math.min(23, Math.floor(event.x / root.cell)))
        onExited: root.hovered = -1
    }
    ChartTip {
        shown: root.hovered >= 0
        value: shown ? (root.source.hourSeconds(root.hovered) > 0 ? App.longTime(root.source.hourSeconds(root.hovered)) : qsTr("nothing")) : ""
        name: shown ? root.source.hourName(root.hovered) : ""
        at: Qt.point(root.inset + (root.hovered % 24 + 0.5) * root.cell, Math.floor(root.hovered / 24) * root.row)
        space: root
    }
}
