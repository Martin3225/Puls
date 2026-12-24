import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A page of cards that scrolls when it does not fit.
Flickable {
    id: root

    default property alias content: column.data
    property real maximumWidth: 820

    contentHeight: column.implicitHeight + 32
    boundsBehavior: Flickable.StopAtBounds
    acceptedButtons: Qt.NoButton
    clip: true
    ScrollBar.vertical: SlimScroll {}

    ColumnLayout {
        id: column

        x: Math.max(18, (root.width - width) / 2)
        y: 8
        width: Math.min(root.maximumWidth, root.width - 36)
        spacing: 18
    }
    SmoothWheel {
        flick: root
    }
}
