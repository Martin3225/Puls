import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// A page of cards that scrolls when it does not fit. The cards fade out below the tabs.
Flickable {
    id: root

    default property alias content: column.data
    property real maximumWidth: 820
    readonly property alias wheel: wheel

    contentHeight: column.implicitHeight + 36
    boundsBehavior: Flickable.StopAtBounds
    acceptedButtons: Qt.NoButton
    clip: true
    ScrollBar.vertical: SlimScroll {}

    ColumnLayout {
        id: column

        x: Math.max(18, (root.width - width) / 2)
        y: veil.soft
        width: Math.min(root.maximumWidth, root.width - 36)
        spacing: 18
    }
    SmoothWheel {
        id: wheel

        flick: root
    }
    Veil {
        id: veil

        parent: root // does not scroll
        width: root.width
        height: soft
        startsAt: 56
    }
}
