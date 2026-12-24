import QtQuick
import QtQuick.Layouts

// A titled card on a page.
ColumnLayout {
    id: root

    property string title
    default property alias content: inner.data

    Layout.fillWidth: true
    spacing: 8

    Label {
        Layout.leftMargin: 4
        text: root.title
        color: Theme.dim
        font.pixelSize: 13
        font.weight: Font.DemiBold
        visible: root.title
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: inner.implicitHeight + 20
        radius: 16
        color: Theme.card

        ColumnLayout {
            id: inner

            x: 18
            y: 10
            width: parent.width - 36
            spacing: 6
        }
    }
}
