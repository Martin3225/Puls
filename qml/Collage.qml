import QtQuick

// One cover, or four of them, in a 16:9 picture.
Item {
    id: root

    property var covers: []
    property real radius: 11
    readonly property bool single: covers.length < 4
    readonly property real gap: 3

    height: Math.round(width * 9 / 16)

    Repeater {
        model: root.single ? 1 : 4

        Thumb {
            required property int index

            width: root.single ? root.width : (root.width - root.gap) / 2
            height: root.single ? root.height : (root.height - root.gap) / 2
            x: index % 2 * (width + root.gap)
            y: Math.floor(index / 2) * (height + root.gap)
            radius: root.single ? root.radius : root.radius * 0.64
            cover: root.covers[index] ?? ""
        }
    }
}
