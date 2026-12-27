import QtQuick

// What the reference of the mode on the screen was made from, and the button for making another one.
Card {
    id: root

    required property bool canCreate
    required property bool liveMode
    required property ReferenceViewModel reference

    signal createRequested

    title: `검사 기준 · ${liveMode ? "실시간 캡처" : "데이터셋"} 모드용`

    Text {
        bottomPadding: 2
        color: Theme.ink
        elide: Text.ElideRight
        font.bold: true
        font.pixelSize: Theme.text
        maximumLineCount: 2
        text: root.reference.name
        textFormat: Text.PlainText
        topPadding: 3
        visible: root.reference.exists
        width: parent.width
        wrapMode: Text.Wrap
    }

    Text {
        bottomPadding: 3
        color: Theme.muted
        font.pixelSize: Theme.smallText
        text: root.reference.detailText
        topPadding: 2
        visible: root.reference.exists
    }

    Text {
        bottomPadding: 3
        color: Theme.muted
        font.pixelSize: Theme.text
        text: "없음 · 이 모드에서는 판정하지 않습니다"
        topPadding: 3
        visible: !root.reference.exists
    }

    Item {
        height: 8
        width: parent.width
    }

    ActionButton {
        enabled: root.canCreate
        objectName: "createButton"
        text: "검사 기준 만들기"
        width: parent.width

        onClicked: root.createRequested()
    }
}
