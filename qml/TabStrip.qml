import QtQuick

Row {
    id: root

    required property var tabs
    property string current
    property real room: 10000 // for the whole strip; the tabs get narrower when it is scarce
    readonly property bool labels: room > tabs.length * 46 + 110
    readonly property real tabWidth: Math.max(28, Math.min(44, Math.floor((room + spacing) / tabs.length) - spacing))
    property string busy // the page on which something is going on

    signal chosen(string page)

    spacing: 2

    Repeater {
        model: root.tabs

        Item {
            id: tab

            required property var modelData
            readonly property string tip: modelData.label
            readonly property bool active: modelData.page === root.current
            readonly property bool wide: active && root.labels

            width: wide ? label.implicitWidth + 62 : root.tabWidth
            height: 40
            clip: widthAnimation.running
            Accessible.role: Accessible.PageTab
            Accessible.name: modelData.label

            Behavior on width {
                NumberAnimation {
                    id: widthAnimation

                    duration: 200
                    easing.type: Easing.OutCubic
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: 13
                color: Theme.text
                opacity: tab.active ? 0.13 : mouse.containsMouse ? 0.08 : 0
            }
            Icon {
                id: icon

                x: tab.wide ? 16 : (root.tabWidth - width) / 2
                anchors.verticalCenter: parent.verticalCenter
                name: tab.modelData.icon
                size: 20
                color: tab.active ? Theme.text : Theme.dim
            }
            Label {
                id: label

                x: 46
                anchors.verticalCenter: parent.verticalCenter
                text: tab.modelData.label
                font.weight: Font.Medium
                visible: tab.wide
            }
            Rectangle {
                x: icon.x + icon.width - 3
                y: 8
                width: 8
                height: 8
                radius: 4
                color: Theme.accent
                visible: tab.modelData.page === root.busy
            }
            MouseArea {
                id: mouse

                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.chosen(tab.modelData.page)
            }
            Loader {
                active: mouse.containsMouse && !tab.wide
                sourceComponent: Tip {
                    parent: tab
                    text: tab.modelData.label
                    visible: mouse.containsMouse
                }
            }
        }
    }
}
