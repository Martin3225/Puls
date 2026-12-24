import QtQuick
import QtQuick.Effects
import Puls

// The video that belongs to the song. There is one for the whole window and it moves between the place
// of the cover and the stage, so it does not have to be loaded again.
Item {
    id: root

    property bool active: false
    property string videoId
    property real radius: 18
    property bool raised: true // with a shadow
    readonly property VideoItem player: loader.item as VideoItem
    readonly property bool ready: active && (player?.ready ?? false)
    readonly property string error: player?.error ?? ""
    readonly property real aspect: player?.aspect ?? 16 / 9

    anchors.centerIn: parent
    width: Math.round(Math.min(parent?.width ?? 0, (parent?.height ?? 0) * aspect))
    height: Math.round(width / aspect)
    opacity: ready ? 1 : 0

    Behavior on opacity {
        NumberAnimation {
            duration: 350
        }
    }

    RectangularShadow {
        anchors.fill: parent
        anchors.topMargin: 10
        anchors.bottomMargin: -10
        radius: root.radius
        blur: 38
        color: Theme.dark ? "#80000000" : "#40000000"
        visible: root.raised
    }
    Item {
        anchors.fill: parent
        layer.enabled: root.radius > 0 && root.ready
        layer.effect: ShaderEffect {
            readonly property real corner: root.radius
            readonly property size size: Qt.size(width, height)

            vertexShader: "qrc:/shaders/quad.vert.qsb"
            fragmentShader: "qrc:/shaders/cut.frag.qsb"
        }

        Loader {
            id: loader

            anchors.fill: parent
            active: root.active
            sourceComponent: VideoItem {
                videoId: root.videoId
            }
        }
    }
}
