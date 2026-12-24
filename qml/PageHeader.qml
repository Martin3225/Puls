import QtQuick
import QtQuick.Layouts

// The line under the tabs: an optional way back, a title and whatever the page puts next to it.
RowLayout {
    id: root

    property string title
    property string subtitle
    property bool canGoBack: false
    default property alias content: extras.data

    signal back

    height: 54
    spacing: 8

    IconButton {
        Layout.leftMargin: 10
        icon: "back"
        tip: qsTr("Back")
        visible: root.canGoBack
        onClicked: root.back()
    }
    Column {
        Layout.fillWidth: true
        Layout.leftMargin: root.canGoBack ? 0 : 18
        visible: root.title

        Label {
            width: parent.width
            text: root.title
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
        Label {
            width: parent.width
            text: root.subtitle
            color: Theme.dim
            font.pixelSize: 13
            visible: root.subtitle
        }
    }
    RowLayout {
        id: extras

        Layout.fillWidth: !root.title
        Layout.leftMargin: root.title ? 0 : 16
        Layout.rightMargin: 14
        spacing: 6
    }
}
