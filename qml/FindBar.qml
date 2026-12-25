import QtQuick

// The box for searching a page. It slides out when somebody asks for it and leaves with Escape, an
// empty one also as soon as it gets out of sight.
Item {
    id: root

    property bool open: false
    property alias text: box.text
    property alias placeholderText: box.placeholderText
    property Item list // gets the keys before the box does

    signal accepted

    function show() {
        open = true;
        box.forceActiveFocus();
        box.selectAll();
    }
    function close() {
        box.clear();
        box.focus = false;
        open = false;
    }

    height: open ? 54 : 0
    clip: true
    visible: open || height > 0
    onVisibleChanged: {
        if (!visible && !text)
            close();
    }

    Behavior on height {
        NumberAnimation {
            duration: Theme.quick
            easing.type: Easing.OutCubic
        }
    }

    TextBox {
        id: box

        x: 16
        y: root.height - height - 8
        width: parent.width - 32
        icon: "search"
        clearable: true
        Keys.forwardTo: root.list ? [root.list] : []
        Keys.onEscapePressed: root.close()
        onAccepted: root.accepted()
    }
}
