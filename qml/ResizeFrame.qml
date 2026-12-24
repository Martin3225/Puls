import QtQuick

// Invisible edges for resizing the frameless window.
Item {
    id: root

    required property Window window

    component Edge: MouseArea {
        required property int edges

        acceptedButtons: Qt.LeftButton
        onPressed: root.window.startSystemResize(edges)
    }

    readonly property int thin: 5
    readonly property int corner: 12

    Edge {
        edges: Qt.TopEdge
        width: parent.width
        height: root.thin
        cursorShape: Qt.SizeVerCursor
    }
    Edge {
        edges: Qt.BottomEdge
        y: parent.height - height
        width: parent.width
        height: root.thin
        cursorShape: Qt.SizeVerCursor
    }
    Edge {
        edges: Qt.LeftEdge
        width: root.thin
        height: parent.height
        cursorShape: Qt.SizeHorCursor
    }
    Edge {
        edges: Qt.RightEdge
        x: parent.width - width
        width: root.thin
        height: parent.height
        cursorShape: Qt.SizeHorCursor
    }
    Edge {
        edges: Qt.TopEdge | Qt.LeftEdge
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeFDiagCursor
    }
    Edge {
        edges: Qt.BottomEdge | Qt.RightEdge
        x: parent.width - width
        y: parent.height - height
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeFDiagCursor
    }
    Edge {
        edges: Qt.TopEdge | Qt.RightEdge
        x: parent.width - width
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeBDiagCursor
    }
    Edge {
        edges: Qt.BottomEdge | Qt.LeftEdge
        y: parent.height - height
        width: root.corner
        height: root.corner
        cursorShape: Qt.SizeBDiagCursor
    }
}
