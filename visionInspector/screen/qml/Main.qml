import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs

// The window of the program. A person who closes it ends the program, which can take until the running work has ended.
Window {
    id: root

    required property CameraViewModel cameras
    required property InspectorViewModel inspector
    required property NoticeViewModel notice
    required property ReferenceViewModel reference
    required property SelectionViewModel selection

    // Write a path as an address, in which some characters have a meaning of their own.
    function getAddress(path: string): url {
        return path === "" ? "" : "file://" + path.split("/").map(name => encodeURIComponent(name)).join("/");
    }

    // These signals begin with a capital letter, for which QML has no handlers.
    Component.onCompleted: {
        inspector.FolderDialogRequested.connect(folderDialog.open);
        inspector.ReferenceDialogRequested.connect(referenceDialog.open);
        inspector.ReadyToQuit.connect(close);
    }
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

    TopBar {
        id: topBar

        cameras: root.cameras
        inspector: root.inspector
        width: parent.width

        onFolderRequested: folderDialog.open()
    }

    NoticeBar {
        id: noticeBar

        anchors.top: topBar.bottom
        notice: root.notice
        width: parent.width
    }

    ImageView {
        id: view

        anchors {
            bottom: summaryBar.top
            left: parent.left
            right: side.left
            top: noticeBar.bottom
        }
        cameraCount: root.cameras.names.length
        imageCount: strip.count
        liveMode: root.inspector.liveMode
        searchingCameras: root.cameras.searching
        selection: root.selection
    }

    Item {
        id: side

        anchors {
            bottom: summaryBar.top
            right: parent.right
            top: noticeBar.bottom
        }
        width: 316

        Rectangle {
            color: Theme.line
            height: parent.height
            width: 1
        }

        // The verdict scrolls when it is too high for the window, so that the buttons below it never leave the window.
        Flickable {
            id: verdictArea

            readonly property int selectedIndex: root.selection.index

            // The verdict on another image is read from its beginning.
            onSelectedIndexChanged: contentY = 0

            ScrollBar.vertical: ScrollBar {
                policy: verdictArea.interactive ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }

            boundsBehavior: Flickable.StopAtBounds
            clip: true
            contentHeight: verdictPanel.height
            height: Math.min(contentHeight, side.height - sensitivityPanel.height - referencePanel.height - 4 * 8)
            interactive: contentHeight > height
            objectName: "verdictArea"
            width: 299
            x: 9
            y: 8

            VerdictPanel {
                id: verdictPanel

                selection: root.selection
                width: parent.width
            }
        }

        SensitivityPanel {
            id: sensitivityPanel

            anchors {
                left: verdictArea.left
                right: verdictArea.right
                top: verdictArea.bottom
                topMargin: 8
            }
            inspector: root.inspector
        }

        ReferencePanel {
            id: referencePanel

            anchors {
                left: verdictArea.left
                right: verdictArea.right
                top: sensitivityPanel.bottom
                topMargin: 8
            }
            canCreate: root.inspector.canChangeSettings
            liveMode: root.inspector.liveMode
            reference: root.reference

            onCreateRequested: referenceDialog.open()
        }
    }

    SummaryBar {
        id: summaryBar

        anchors.bottom: strip.top
        inspector: root.inspector
        width: parent.width
    }

    ImageStrip {
        id: strip

        anchors.bottom: statusLine.top
        list: root.inspector.list
        liveMode: root.inspector.liveMode
        readingLargeImage: view.reading
        selection: root.selection
        width: parent.width
    }

    StatusLine {
        id: statusLine

        anchors.bottom: parent.bottom
        inspector: root.inspector
        width: parent.width
    }

    FolderDialog {
        id: folderDialog

        currentFolder: root.getAddress(root.inspector.datasetFolder)
        objectName: "imageFolderDialog"

        onAccepted: root.inspector.SelectFolder(selectedFolder)
    }

    ReferenceDialog {
        id: referenceDialog

        liveMode: root.inspector.liveMode
        objectName: "referenceDialog"
        reference: root.reference
    }

    QuitDialog {
        inspector: root.inspector
        objectName: "quitDialog"
    }
}
