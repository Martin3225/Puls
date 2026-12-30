import QtQuick

// The box for searching a page. It slides out when somebody asks for it and leaves with Escape, an
// empty one also as soon as it gets out of sight.
Item {
    id: root

    property bool open: false
    property alias text: box.text
    property alias placeholderText: box.placeholderText
    property var list // gets the keys that move in it: press(key, typing)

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
        if (!visible)
            box.focus = false;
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
        Keys.onPressed: event => {
            const plain = !(event.modifiers & ~Qt.KeypadModifier) || event.key === Qt.Key_Backtab;
            event.accepted = plain && (root.list?.press(event.key, true) ?? false);
        }
        Keys.onEscapePressed: root.close()
        // Without this the window's shortcut takes Enter, which knows only what the arrows chose.
        Keys.onShortcutOverride: event => {
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & ~Qt.KeypadModifier))
                event.accepted = true;
        }
        onAccepted: root.accepted()
    }
}
