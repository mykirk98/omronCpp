import QtQuick
import QtQuick.Controls.Basic

// A window in the middle of the window of the program. While it is open, what is behind it is shaded and gets neither the mouse nor the keys.
Popup {
    anchors.centerIn: Overlay.overlay
    focus: true
    horizontalPadding: 20
    modal: true
    verticalPadding: 18

    Overlay.modal: Rectangle {
        color: Theme.shade
    }
    background: Rectangle {
        color: Theme.panel
        radius: 10
    }
}
