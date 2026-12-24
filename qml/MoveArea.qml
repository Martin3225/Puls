import QtQuick

// An empty part of the window that moves it, like a title bar.
Item {
    DragHandler {
        target: null
        onActiveChanged: {
            if (active)
                Window.window.startSystemMove();
        }
    }
    TapHandler {
        gesturePolicy: TapHandler.DragThreshold
        onDoubleTapped: Window.window.visibility === Window.Maximized ? Window.window.showNormal() : Window.window.showMaximized()
    }
}
