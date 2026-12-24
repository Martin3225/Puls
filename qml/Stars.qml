import QtQuick

Row {
    id: root

    property int rating: 0
    property real size: 20

    signal rated(int value)

    Repeater {
        model: 5

        MouseArea {
            id: star

            required property int index

            width: root.size + 8
            height: root.size + 8
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.rated(root.rating === index + 1 ? 0 : index + 1)

            Icon {
                anchors.centerIn: parent
                name: star.index < root.rating ? "star-filled" : "star"
                size: root.size
                color: star.index < root.rating ? Theme.accent : star.containsMouse ? Theme.text : Theme.faint
            }
        }
    }
}
