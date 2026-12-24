import QtQuick

// A blurred cover as a background of its own.
Item {
    id: root

    property string cover
    property real dim: 0.35
    property real radius: 0

    Image {
        id: picture

        source: root.cover ? root.cover + "/blur" : ""
        visible: false
    }
    ShaderEffect {
        readonly property Image first: picture
        readonly property Image second: picture
        readonly property real blend: 0
        readonly property real pulse: 0
        readonly property real darkness: 1
        readonly property real dim: root.dim
        readonly property color base: "#121317"
        readonly property size size: Qt.size(width, height)
        readonly property real radius: root.radius
        readonly property vector4d part: Qt.vector4d(0, 0, 1, 1)
        readonly property real fade: 0

        anchors.fill: parent
        blending: true
        vertexShader: "qrc:/shaders/quad.vert.qsb"
        fragmentShader: "qrc:/shaders/backdrop.frag.qsb"
    }
}
