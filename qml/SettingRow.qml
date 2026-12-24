import QtQuick
import QtQuick.Layouts

// A name with a note and the control on the right, or below them when little room would be left.
GridLayout {
    id: root

    property string title
    property string note
    default property alias control: holder.data

    readonly property bool stacked: width > 0 && width - holder.implicitWidth - columnSpacing < Math.min(120, Math.max(name.implicitWidth, about.implicitWidth))

    Layout.fillWidth: true
    Layout.minimumHeight: 58
    Layout.topMargin: stacked ? 8 : 0
    Layout.bottomMargin: Layout.topMargin
    columns: stacked ? 1 : 2
    columnSpacing: 16
    rowSpacing: 8

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2

        Label {
            id: name

            Layout.fillWidth: true
            text: root.title
            font.weight: Font.Medium
            wrapMode: Text.Wrap
        }
        Label {
            id: about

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
