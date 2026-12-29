import QtQuick
import QtQuick.Controls.Basic

// The values of the selected camera with what changes them, or a hint while it has none to show. It is as high as what it shows.
Card {
    id: root

    required property CameraSettingsViewModel settings
    readonly property bool valuesShown: settings.kind === "values"

    title: "설정"

    // The name of a setting and its value.
    component SettingLine: Item {
        id: line

        required property string name
        // Whether the setting has a value and not only a text about it.
        property bool strong: true
        required property string value

        height: 20
        width: parent.width

        Text {
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.ink
            font.pixelSize: Theme.text
            text: line.name
        }

        Text {
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            color: line.strong ? Theme.ink : Theme.muted
            font.bold: line.strong
            font.pixelSize: Theme.text
            text: line.value
        }
    }

    // A setting that a person changes with a slider.
    component SettingSlider: Column {
        id: setting

        property alias from: slider.from
        required property string name
        property alias snapMode: slider.snapMode
        property alias stepSize: slider.stepSize
        property alias to: slider.to
        required property real value
        required property string valueText

        // Tells each value while the hand is on the slider, and the last one again with `released` when it lets go.
        signal chosen(value: real, released: bool)

        topPadding: 6
        width: parent.width

        SettingLine {
            name: setting.name
            value: setting.valueText
        }

        ValueSlider {
            id: slider

            // Whether `chosen` still has to tell that the hand let go. A press that leaves the value as it is must not reach the camera. The slider takes only whole steps, so a press can also move a value that is between two of them.
            property bool moving: false

            // An arrow key is released somewhere else when the focus moved on before.
            onActiveFocusChanged: if (!activeFocus)
                pressed = false
            onMoved: {
                moving = pressed;
                setting.chosen(value, !pressed);
            }
            onPressedChanged: if (!pressed && moving) {
                moving = false;
                setting.chosen(value, true);
            }

            // At one image per second there is nothing to choose.
            enabled: to > from
            objectName: `${setting.objectName}Slider`
            value: setting.value
            width: parent.width
        }
    }

    SettingSlider {
        enabled: root.settings.canChange
        name: "노출 시간"
        objectName: "exposure"
        // About 6 percent of an exposure time, and about a pixel of the slider.
        stepSize: 0.005
        value: root.settings.exposurePosition
        valueText: root.settings.exposureText
        visible: root.valuesShown

        onChosen: (value, released) => root.settings.SetExposurePosition(value, released)
    }

    SettingSlider {
        enabled: root.settings.canChange
        from: root.settings.gainMinimum
        name: "게인"
        objectName: "gain"
        stepSize: 1
        to: root.settings.gainMaximum
        value: root.settings.gain
        valueText: root.settings.gainText
        visible: root.valuesShown

        onChosen: (value, released) => root.settings.SetGain(value, released)
    }

    Column {
        topPadding: 6
        visible: root.valuesShown
        width: parent.width

        SettingLine {
            name: "화이트 밸런스"
            strong: root.settings.color
            value: root.settings.balancing ? "맞추는 중" : root.settings.balanceText
        }

        Item {
            height: 4
            visible: balanceButton.visible
            width: parent.width
        }

        ActionButton {
            id: balanceButton

            enabled: root.settings.canChange
            font.pixelSize: Theme.smallText
            implicitHeight: 27
            objectName: "balanceButton"
            text: root.settings.balancing ? "그만" : "한 번 맞추기"
            visible: root.settings.color
            width: parent.width

            onClicked: {
                if (root.settings.balancing)
                    root.settings.StopBalance();
                else
                    root.settings.BalanceOnce();
            }
        }
    }

    SettingSlider {
        enabled: root.settings.canChange
        from: 1
        name: "초당 장수"
        objectName: "frameRate"
        snapMode: Slider.SnapAlways
        stepSize: 1
        to: root.settings.frameRateMaximum
        value: root.settings.frameRate
        valueText: `${root.settings.frameRateText} (최대 ${root.settings.frameRateMaximum})`
        visible: root.valuesShown

        onChosen: (value, released) => root.settings.SetFrameRate(value, released)
    }

    Text {
        bottomPadding: root.valuesShown ? 0 : 4
        color: Theme.muted
        font.pixelSize: root.valuesShown ? Theme.smallText : Theme.text
        text: root.settings.hintText
        topPadding: 6
        visible: text !== ""
        width: parent.width
        wrapMode: Text.Wrap
    }
}
