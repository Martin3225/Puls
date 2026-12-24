import QtQuick
import QtQuick.Layouts

RowLayout {
    id: root

    property string title
    property string note
    default property alias control: holder.data

    Layout.fillWidth: true
    Layout.minimumHeight: 58
    spacing: 16

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2

        Label {
            Layout.fillWidth: true
            text: root.title
            font.weight: Font.Medium
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: root.note
            color: Theme.dim
            font.pixelSize: 13
            wrapMode: Text.Wrap
            visible: root.note
        }
    }
    Row {
        id: holder

        spacing: 8
    }
}
