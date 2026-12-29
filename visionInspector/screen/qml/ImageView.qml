pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

// The selected image with every defect region on it, or what a person can do while there is none.
Rectangle {
    id: root

    // How many cameras were found. Only the live mode needs one.
    required property int cameraCount
    // How many images the list has.
    required property int imageCount
    required property bool liveMode
    required property bool searchingCameras
    required property SelectionViewModel selection
    // An image is being read. `ImageStrip` needs to know.
    readonly property bool reading: picture.status === Image.Loading
    readonly property url wantedSource: selection.verdictKind === "unreadable" ? "" : selection.source
    readonly property bool unreadable: selection.verdictKind === "unreadable" || (picture.status === Image.Error && picture.source === selection.source)
    // The regions wait for their own image, because the last image stays until the next one is read.
    readonly property var regions: !unreadable && picture.shownSource === selection.source ? selection.regions : []

    // Tell a person why there is no image.
    function getTitle(): string {
        if (unreadable)
            return "이 파일을 읽지 못했습니다";

        if (liveMode)
            return cameraCount > 0 || searchingCameras ? "찍은 이미지가 없습니다" : "카메라가 없습니다";

        return imageCount > 0 ? `이미지 ${imageCount}장을 검사할 준비가 됐습니다` : "검사할 이미지가 없습니다";
    }

    // Tell a person how to get an image.
    function getHint(): string {
        if (unreadable)
            return "이 이미지는 건너뛰고 다음 이미지를 검사했습니다.";

        if (liveMode)
            return cameraCount > 0 ? "「시작」을 누르면 한 장씩 찍어 검사합니다." : "카메라를 찾으면 여기에 찍은 이미지가 나옵니다.";

        return imageCount > 0 ? "「시작」을 누르면 차례로 검사합니다." : "1. 「검사 기준 만들기」로 정상 이미지에서 검사 기준을 만듭니다.\n2. 「폴더 선택」으로 검사할 이미지 폴더를 고릅니다.\n3. 「시작」을 누릅니다.";
    }

    // Read the selected image, but not before the last read is complete. An inspection can be faster than the reads, and would stop each of them.
    function readSelected() {
        if (picture.status !== Image.Loading)
            picture.source = wantedSource;
    }

    // Find where a pixel of the original image is drawn. Whole numbers are the middles of pixels.
    function findInView(pixel: point): point {
        return Qt.point((width - picture.paintedWidth) / 2 + (pixel.x + 0.5) * picture.paintedWidth / selection.imageWidth, (height - picture.paintedHeight) / 2 + (pixel.y + 0.5) * picture.paintedHeight / selection.imageHeight);
    }

    // Later, because Qt reads what was asked for last first, and the list asks for its tiles at the same time.
    onWantedSourceChanged: Qt.callLater(readSelected)

    clip: true
    color: Theme.view

    Image {
        id: picture

        property url shownSource

        anchors.fill: parent
        asynchronous: true
        cache: false
        fillMode: Image.PreserveAspectFit
        objectName: "picture"
        retainWhileLoading: true
        sourceSize: Qt.size(width, height)
        visible: !message.visible

        onStatusChanged: {
            if (status === Image.Loading)
                return;

            shownSource = status === Image.Ready ? source : "";
            Qt.callLater(root.readSelected);
        }
    }

    Repeater {
        model: root.regions

        Shape {
            id: region

            required property var modelData
            readonly property list<point> outline: modelData.points.map(corner => root.findInView(corner))

            anchors.fill: parent
            objectName: "region"
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                fillColor: "#29e5352b"
                joinStyle: ShapePath.RoundJoin
                strokeColor: "#ff453a"
                strokeWidth: 3

                PathPolyline {
                    path: [...region.outline, region.outline[0]]
                }
            }
        }
    }

    Rectangle {
        color: "#8c000000"
        height: 24
        objectName: "caption"
        radius: 5
        visible: caption.text !== "" && !root.unreadable
        width: caption.width + 16
        x: 10
        y: 10

        Text {
            id: caption

            anchors.centerIn: parent
            color: Theme.viewLabel
            elide: Text.ElideMiddle
            font.family: Theme.fixedWidthFont
            font.pixelSize: Theme.smallText
            text: root.selection.caption
            textFormat: Text.PlainText
            width: Math.min(implicitWidth, root.width - 36)
        }
    }

    // The numbers come after the outlines and the name, so that nothing covers a number.
    Repeater {
        model: root.regions

        Rectangle {
            id: marker

            required property var modelData
            readonly property list<point> outline: modelData.points.map(corner => root.findInView(corner))

            border.color: "white"
            border.width: 2
            color: "#e5352b"
            height: 26
            objectName: "regionNumber"
            radius: 13
            width: 26
            // Next to the region and not on it, as far as there is room in the view.
            x: Math.max(4, Math.min(...outline.map(corner => corner.x)) - width)
            y: Math.max(4, Math.min(...outline.map(corner => corner.y)) - height)

            Text {
                anchors.centerIn: parent
                color: "white"
                font.bold: true
                font.pixelSize: 13
                text: marker.modelData.number
            }
        }
    }

    Rectangle {
        anchors {
            bottom: parent.bottom
            bottomMargin: 14
            horizontalCenter: parent.horizontalCenter
        }
        border.color: "#7b8494"
        color: "#d114171c"
        height: noReference.height + 14
        radius: height / 2
        visible: root.selection.noReference
        width: noReference.width + 30

        Text {
            id: noReference

            anchors.centerIn: parent
            color: "white"
            font.pixelSize: Theme.text
            text: "검사 기준 없음 · 판정하지 않았습니다"
        }
    }

    Column {
        id: message

        anchors.centerIn: parent
        spacing: 8
        visible: root.selection.index < 0 || root.unreadable
        width: parent.width - 48

        Text {
            color: Theme.viewTitle
            font.bold: true
            font.pixelSize: 15
            horizontalAlignment: Text.AlignHCenter
            text: root.getTitle()
            width: parent.width
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#2a2f37"
            height: 20
            radius: 4
            visible: root.unreadable
            width: file.width + 10

            Text {
                id: file

                anchors.centerIn: parent
                color: Theme.viewLabel
                elide: Text.ElideMiddle
                font.family: Theme.fixedWidthFont
                font.pixelSize: Theme.smallText
                text: root.selection.caption
                textFormat: Text.PlainText
                width: Math.min(implicitWidth, root.width - 58)
            }
        }

        Text {
            color: Theme.viewText
            font.pixelSize: Theme.text
            horizontalAlignment: Text.AlignHCenter
            lineHeight: 1.8
            text: root.getHint()
            // An image that is not inspected yet can be broken too, and was not skipped.
            visible: !root.unreadable || root.selection.verdictKind === "unreadable"
            width: parent.width
            wrapMode: Text.Wrap
        }
    }
}
