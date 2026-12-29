import QtQuick

// The window of the program. A person who closes it ends the program, which can take until the running work has ended.
Window {
    id: root

    required property CameraViewModel cameras
    required property InspectorViewModel inspector
    required property NoticeViewModel notice
    required property ReferenceViewModel reference
    required property SelectionViewModel selection

    // This signal begins with a capital letter, for which QML has no handlers.
    Component.onCompleted: inspector.ReadyToQuit.connect(close)
    // Quitting by the menu or the keyboard asks here too.
    onClosing: event => {
        event.accepted = inspector.RequestClose();
    }

    color: Theme.panel
    height: 800
    // Together with a title bar this is still less than 800.
    minimumHeight: 760
    minimumWidth: 1280
    title: "검사 프로그램"
    visible: true
    width: 1320

    InspectWorkspace {
        anchors.fill: parent
        cameras: root.cameras
        inspector: root.inspector
        notice: root.notice
        reference: root.reference
        selection: root.selection
    }
}
