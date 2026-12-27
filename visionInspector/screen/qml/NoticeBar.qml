import QtQuick

// What went wrong, and a button for what a person can do about it. It takes no room without a notice.
Rectangle {
    id: root

    required property NoticeViewModel notice
    readonly property color ink: notice.error ? Theme.errorInk : "#684700"

    color: notice.error ? Theme.errorBackground : "#fff5d9"
    implicitHeight: notice.visible ? Math.max(button.height, message.height) + 17 : 0
    visible: notice.visible

    Text {
        id: kind

        anchors.baseline: message.baseline
        color: root.ink
        font.bold: true
        font.pixelSize: Theme.text
        text: root.notice.error ? "오류" : "알림"
        x: 12
    }

    // A path in the message can have any length, so the message ends after two lines.
    Text {
        id: message

        anchors {
            left: kind.right
            leftMargin: 12
            right: button.left
            rightMargin: 12
            verticalCenter: parent.verticalCenter
        }
        color: root.ink
        elide: Text.ElideRight
        font.pixelSize: Theme.text
        lineHeight: 1.2
        maximumLineCount: 2
        objectName: "message"
        text: root.notice.text
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    ActionButton {
        id: button

        anchors {
            right: parent.right
            rightMargin: 12
            verticalCenter: parent.verticalCenter
        }
        objectName: "noticeButton"
        text: root.notice.buttonText

        onClicked: root.notice.InvokeAction()
    }

    Rectangle {
        anchors.bottom: parent.bottom
        color: root.notice.error ? Theme.errorLine : "#e3b541"
        height: 1
        width: parent.width
    }
}
