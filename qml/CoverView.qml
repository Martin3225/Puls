import QtQuick
import QtQuick.Effects
import Puls

// The cover of the current song: whole, never cropped, whatever its shape.
Item {
    id: root

    property string source: Artwork.cover
    property real radius: 18
    property real pulse: 0
    property bool showSecond: false
    readonly property Item shown: showSecond ? second : first
    readonly property real shownWidth: shown.pictureWidth
    readonly property real shownHeight: shown.pictureHeight

    function address(): string {
        if (!source)
            return "";
        // Asked for in steps, so that resizing the window does not decode a picture per pixel.
        const step = value => Math.max(64, Math.ceil(value * Screen.devicePixelRatio / 64) * 64);
        const width = step(root.width);
        const height = Math.round(width * root.height / Math.max(1, root.width));
        return source + "/round/" + Math.round(radius * 1000 / Math.max(1, root.width)) + "/" + width + "x" + height;
    }
    function follow() {
        const wanted = address();
        const hidden = showSecond ? first : second;
        if (shown.address === wanted && shown.known)
            return;
        // The same cover in another size is swapped in place.
        if (shown.cover === source && shown.known) {
            shown.address = wanted;
            return;
        }
        hidden.cover = source;
        hidden.address = wanted;
        hidden.known = true;
        if (hidden.settled) // nothing to wait for, or it was in the memory
            showSecond = hidden === second;
    }

    onSourceChanged: follow()
    onWidthChanged: resized.restart()
    onHeightChanged: resized.restart()
    Component.onCompleted: follow()

    Timer {
        id: resized
        interval: 60
        onTriggered: root.follow()
    }

    component Slot: Item {
        id: slot

        property string address
        property string cover
        property bool known: false
        readonly property bool failed: picture.status === Image.Error
        readonly property bool settled: !address || failed || picture.status === Image.Ready
        readonly property bool active: root.shown === slot
        readonly property real aspect: cover && picture.implicitHeight > 0 ? picture.implicitWidth / picture.implicitHeight : 16 / 9
        readonly property real pictureWidth: Math.min(root.width, root.height * aspect)
        readonly property real pictureHeight: pictureWidth / aspect

        anchors.fill: parent
        opacity: active ? 1 : 0
        visible: opacity > 0
        scale: (active ? 1 : 0.96) * (1 + 0.035 * root.pulse)

        Behavior on opacity {
            enabled: App.visible
            NumberAnimation {
                duration: 420
                easing.type: Easing.InOutQuad
            }
        }

        RectangularShadow {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 10
            width: slot.pictureWidth
            height: slot.pictureHeight
            radius: root.radius
            blur: 38
            color: Theme.dark ? "#80000000" : "#40000000"
            visible: slot.cover && !slot.failed // it would shine through the empty card
        }
        Rectangle {
            anchors.centerIn: parent
            width: slot.pictureWidth
            height: slot.pictureHeight
            radius: root.radius
            color: Theme.card
            visible: !slot.cover || slot.failed

            Icon {
                anchors.centerIn: parent
                name: "note"
                size: 64
                color: Theme.faint
            }
        }
        Image {
            id: picture

            anchors.centerIn: parent
            width: slot.pictureWidth
            height: slot.pictureHeight
            source: slot.address
            smooth: true
            antialiasing: true // or the edges would jump by whole pixels while the bass moves it
            retainWhileLoading: true
            visible: !slot.failed
            onStatusChanged: {
                if ((status === Image.Ready || status === Image.Error) && slot.cover === root.source)
                    root.showSecond = slot === second;
            }
        }
    }

    Slot {
        id: first
    }
    Slot {
        id: second
    }
}
