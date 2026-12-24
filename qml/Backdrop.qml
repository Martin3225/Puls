import QtQuick
import Puls

// The blurred cover behind everything. Draws a new frame only while it changes.
Item {
    id: root

    property real radius: 0
    property real pulse: 0
    property real dim: 0
    property bool showSecond: false
    // For whoever draws a part of it again.
    readonly property alias first: surface.first
    readonly property alias second: surface.second
    readonly property alias blend: surface.blend
    readonly property alias darkness: surface.darkness
    readonly property string shownBackdrop: (showSecond ? imageB : imageA).source.toString()

    function follow() {
        if (shownBackdrop === Artwork.backdrop)
            return;
        const hidden = showSecond ? imageA : imageB;
        hidden.source = Artwork.backdrop;
        show(hidden); // when it was in the memory
    }
    function show(image: Image) {
        if (image.status === Image.Ready && image.source.toString() === Artwork.backdrop)
            showSecond = image === imageB;
    }

    Component.onCompleted: imageA.source = Artwork.backdrop

    Connections {
        target: Artwork
        function onChanged() {
            root.follow();
        }
    }

    Image {
        id: imageA
        visible: false
        onStatusChanged: root.show(imageA)
    }
    Image {
        id: imageB
        visible: false
        onStatusChanged: root.show(imageB)
    }

    ShaderEffect {
        id: surface

        readonly property Image first: imageA
        readonly property Image second: imageB.status === Image.Ready ? imageB : imageA
        property real blend: root.showSecond ? 1 : 0
        readonly property real pulse: root.pulse
        readonly property real darkness: Theme.dark || root.dim > 0 ? 1 : 0
        readonly property real dim: root.dim
        readonly property color base: root.dim > 0 ? "#121317" : Theme.base
        readonly property size size: Qt.size(width, height)
        readonly property real radius: root.radius
        readonly property vector4d part: Qt.vector4d(0, 0, 1, 1)
        readonly property real fade: 0

        anchors.fill: parent
        blending: root.radius > 0
        vertexShader: "qrc:/shaders/quad.vert.qsb"
        fragmentShader: "qrc:/shaders/backdrop.frag.qsb"

        Behavior on blend {
            enabled: App.visible
            NumberAnimation {
                duration: 700
                easing.type: Easing.InOutQuad
            }
        }
    }
}
