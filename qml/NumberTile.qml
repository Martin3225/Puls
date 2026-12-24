import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root

    property string value
    property string name

    Layout.fillWidth: true
    Layout.preferredWidth: 100
    implicitHeight: 82
    radius: 16
    color: Theme.card
    Accessible.role: Accessible.StaticText
    Accessible.name: name + ": " + value

    Label {
        x: 16
        y: 14
        width: parent.width - 28
        text: root.value
        font.pixelSize: 24
        font.weight: Font.DemiBold
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 15
    }
    Label {
        x: 16
        y: 50
        width: parent.width - 28
        text: root.name
        color: Theme.dim
        font.pixelSize: 13
    }
}
