import QtQuick

// A few options next to each other, one of them chosen.
Rectangle {
    id: root

    required property var options
    property int current: 0

    signal chosen(int index)

    implicitWidth: row.width + 6
    implicitHeight: 36
    radius: height / 2
    color: Theme.card
    border.color: Theme.line

    Row {
        id: row

        x: 3
        anchors.verticalCenter: parent.verticalCenter

        Repeater {
            model: root.options

            Item {
                id: option

                required property int index
                required property string modelData

                width: label.implicitWidth + 26
                height: 30

                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: option.index === root.current ? Theme.accent : Theme.text
                    opacity: option.index === root.current ? 1 : mouse.containsMouse ? 0.1 : 0
                }
                Label {
                    id: label

                    anchors.centerIn: parent
                    text: option.modelData
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    color: option.index === root.current ? Theme.accentInk : Theme.text
                }
                MouseArea {
                    id: mouse

                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.chosen(option.index)
                }
            }
        }
    }
}
