import QtQuick

// A small 16:9 picture of a cover, always showing all of it.
Item {
    id: root

    property string cover
    property real radius: 8
    readonly property int pixels: Math.ceil(width * Screen.devicePixelRatio / 32) * 32

    height: Math.round(width * 9 / 16)

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: Theme.card
        visible: picture.status !== Image.Ready

        Icon {
            anchors.centerIn: parent
            name: "note"
            size: Math.min(36, root.height * 0.5)
            color: Theme.faint
            visible: !root.cover
        }
    }
    Image {
        id: picture

        anchors.fill: parent
        source: root.cover && root.pixels > 0 ? root.cover + "/tile/" + Math.round(root.radius * root.pixels / root.width) : ""
        sourceSize: Qt.size(root.pixels, Math.round(root.pixels * 9 / 16))
        visible: status === Image.Ready
    }
}
