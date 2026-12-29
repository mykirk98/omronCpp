import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs

// The workspace for inspecting images: everything a person sees and does there, and the windows that open over it.
Item {
    id: root

    required property CameraViewModel cameras
    required property InspectorViewModel inspector
    required property NoticeViewModel notice
    required property ReferenceViewModel reference
    required property SelectionViewModel selection
    // Room at the beginning of the tool bar for the buttons that change the workspace.
    required property real switchWidth
    // Whether one of the windows is open that belong to this workspace.
    readonly property bool windowOpen: folderDialog.visible || quitDialog.visible || referenceDialog.visible

    // Write a path as an address, in which some characters have a meaning of their own.
    function getAddress(path: string): url {
        return path === "" ? "" : "file://" + path.split("/").map(name => encodeURIComponent(name)).join("/");
    }

    // These signals begin with a capital letter, for which QML has no handlers.
    Component.onCompleted: {
        inspector.FolderDialogRequested.connect(folderDialog.open);
        inspector.ReferenceDialogRequested.connect(referenceDialog.open);
    }

    TopBar {
        id: topBar

        cameras: root.cameras
        inspector: root.inspector
        objectName: "topBar"
        switchWidth: root.switchWidth
        width: parent.width

        onFolderRequested: folderDialog.open()
    }

    NoticeBar {
        id: noticeBar

        anchors.top: topBar.bottom
        buttonText: root.notice.buttonText
        error: root.notice.error
        shown: root.notice.visible
        text: root.notice.text
        width: parent.width

        onActionRequested: root.notice.InvokeAction()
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
        id: quitDialog

        inspector: root.inspector
        objectName: "quitDialog"
    }
}
