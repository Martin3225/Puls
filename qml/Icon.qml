import QtQuick

Image {
    property string name
    property color color: Theme.text
    property real size: 20

    width: size
    height: size
    sourceSize: Qt.size(Math.round(size * Screen.devicePixelRatio), Math.round(size * Screen.devicePixelRatio))
    source: name && size >= 1 ? "image://icon/" + name + "/" + color.toString().slice(1) : ""
}
