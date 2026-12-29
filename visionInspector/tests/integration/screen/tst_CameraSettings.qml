import QtQuick
import QtTest
import VisionInspector

// The boxes on the right of the camera workspace, with the program and its cameras in memory behind them. The window is in its smallest size.
Rectangle {
    id: main

    color: Theme.chrome
    height: 800
    width: 1280

    Component {
        id: sideColumn

        Rectangle {
            id: side

            readonly property PresetPanel presets: presetPanel
            required property CameraSettingsViewModel settings

            anchors {
                bottom: parent.bottom
                right: parent.right
                top: parent.top
            }
            border.color: Theme.line
            color: Theme.panel
            width: 300

            Column {
                anchors {
                    fill: parent
                    leftMargin: 9
                    margins: 8
                }
                spacing: 8

                CameraSettingsPanel {
                    objectName: "settingsPanel"
                    settings: side.settings
                    width: parent.width
                }

                BrightnessPanel {
                    objectName: "brightnessPanel"
                    settings: side.settings
                    width: parent.width
                }

                PresetPanel {
                    id: presetPanel

                    objectName: "presetPanel"
                    settings: side.settings
                    width: parent.width
                }
            }
        }
    }

    TestCase {
        name: "CameraSettings"
        when: windowShown

        // The program behind the boxes of the test that runs.
        property CameraDeskViewModel desk: null
        property Item side: null

        // The cameras, which are described in `CameraWorkspaceSetup.h`.
        readonly property string grey: "SERIAL1"
        readonly property string otherModel: "SERIAL3"
        readonly property string lost: "SERIAL5"
        readonly property string color: "SERIAL6"

        readonly property string saveProblem: "설정을 저장하지 못했습니다. 디스크의 남은 공간을 확인해 주세요."
        readonly property string sameName: "같은 이름의 설정이 있습니다. 저장하면 바꿉니다."

        function init() {
            // What QML complains about, and not what Qt says about the fonts of this computer.
            failOnWarning(/\.qml:/);
        }

        function cleanup() {
            side = null;
            desk = null;
        }

        // Start a program in a state of the mockup and show its boxes.
        function start(state) {
            desk = setup.StartCameraProgram(state).cameraDesk;
            side = createTemporaryObject(sideColumn, main, {
                "settings": desk.settings
            });
            waitForPolish(main.Window.window);
        }

        // Wait for something that a job of the program does. A busy computer may take long for it.
        function waitFor(condition) {
            tryVerify(condition, 30000);
        }

        function find(name, part = side) {
            const items = setup.FindItems(part, name);
            compare(items.length, 1, name);
            return items[0];
        }

        function click(name, part = side) {
            // The items only move to their places when the next picture is drawn.
            waitForPolish(main.Window.window);
            mouseClick(find(name, part));
        }

        function getTexts(panel) {
            return setup.GetTexts(find(panel));
        }

        function getValues(serial) {
            return setup.cameraWorkspace.GetValues(serial);
        }

        // List what can be used.
        function getEnabled() {
            return ["exposureSlider", "gainSlider", "balanceButton", "frameRateSlider", "presetBox", "loadButton", "nameButton"].filter(name => setup.FindItems(side, name).some(item => item.enabled));
        }

        // Find where the middle of the handle of a slider is at a value.
        function getPlace(slider, value) {
            const half = slider.handle.width / 2;
            return half + (slider.width - 2 * half) * (value - slider.from) / (slider.to - slider.from);
        }

        function press(slider) {
            waitForPolish(main.Window.window);
            mousePress(slider, getPlace(slider, slider.value), slider.height / 2);
        }

        function move(slider, value) {
            mouseMove(slider, getPlace(slider, value), slider.height / 2);
        }

        function release(slider, value) {
            mouseRelease(slider, getPlace(slider, value), slider.height / 2);
        }

        // The pictures are for a person to look at.
        function save(name, part = side) {
            wait(100);
            grabImage(part).save(`${setup.screenshotFolder}/camera-settings-${name}.png`);
        }

        function test_shouldShowTheValuesOfAColorCamera() {
            start("camera-single");

            compare(getTexts("settingsPanel"), ["설정", "노출 시간", "9.5 ms", "게인", "0.0 dB", "화이트 밸런스", "빨강 0 · 파랑 0", "한 번 맞추기", "초당 장수", "1장 (최대 8)"]);
            compare(getTexts("presetPanel"), ["저장한 설정", "금속 부품 · 기본", "불러오기", "이름 붙여 저장"]);
            compare(getEnabled(), ["exposureSlider", "gainSlider", "balanceButton", "frameRateSlider", "presetBox", "loadButton", "nameButton"]);
            save("color");
        }

        function test_shouldShowThatAGreyCameraHasNoWhiteBalance() {
            start("camera-grid");

            compare(getTexts("settingsPanel"), ["설정", "노출 시간", "8 ms", "게인", "0.0 dB", "화이트 밸런스", "흑백 카메라에는 없음", "초당 장수", "12장 (최대 70)"]);
            compare(getEnabled(), ["exposureSlider", "gainSlider", "frameRateSlider", "presetBox", "loadButton", "nameButton"]);
            save("grey");
        }

        function test_shouldShowTheLastValuesOfACameraThatCannotBeChanged_data() {
            return [
                {
                    "tag": "camera-lost",
                    "serial": lost,
                    "rate": "3장 (최대 21)",
                    "hint": "다시 연결되면 이 값을 다시 보냅니다."
                },
                {
                    "tag": "camera-inspecting",
                    "serial": grey,
                    "rate": "12장 (최대 70)",
                    "hint": "검사가 쓰는 동안에는 바꿀 수 없습니다."
                }
            ];
        }

        function test_shouldShowTheLastValuesOfACameraThatCannotBeChanged(data) {
            start(data.tag);
            desk.Select(data.serial);

            compare(getTexts("settingsPanel"), ["설정", "노출 시간", "8 ms", "게인", "0.0 dB", "화이트 밸런스", "흑백 카메라에는 없음", "초당 장수", data.rate, data.hint]);
            compare(getEnabled(), []);
            // The brightness is only that of images that arrive.
            compare(getTexts("brightnessPanel"), ["밝기 분포", "하얗게 날아간 곳"]);
            compare(setup.FindItems(side, "bar"), []);
            save(data.tag.replace("camera-", ""));

            const slider = find("exposureSlider");
            const value = slider.value;
            mouseClick(slider, slider.width - 1);
            compare(slider.value, value);
        }

        function test_shouldShowAHintInsteadOfValues_data() {
            return [
                {
                    "tag": "nothing selected",
                    "serial": "",
                    "hint": "카메라를 연결하고 고르면 설정이 여기에 나옵니다."
                },
                {
                    "tag": "not connected",
                    "serial": grey,
                    "hint": "카메라를 연결하고 고르면 설정이 여기에 나옵니다."
                },
                {
                    "tag": "in use",
                    "serial": "SERIAL9",
                    "hint": "다른 프로그램이 쓰고 있는 카메라입니다."
                }
            ];
        }

        function test_shouldShowAHintInsteadOfValues(data) {
            start("camera-found");
            if (data.serial !== "")
                desk.Select(data.serial);

            compare(setup.GetTexts(side), ["설정", data.hint]);
            compare(getEnabled(), []);
            compare(setup.FindItems(side, "exposureSlider"), []);
            save(`hint-${data.tag.replace(" ", "-")}`);
        }

        // The exposure time goes from 0.01 to 1000 ms on a logarithmic scale.
        function test_shouldSendWhatASliderIsMovedTo_data() {
            return [
                {
                    "tag": "exposure",
                    "slider": "exposureSlider",
                    "first": 0.8,
                    "firstSent": 100,
                    "last": 0.4,
                    "lastSent": 1,
                    "text": "1 ms"
                },
                {
                    "tag": "gain",
                    "slider": "gainSlider",
                    "first": 15,
                    "firstSent": 15,
                    "last": 6,
                    "lastSent": 6,
                    "text": "6.0 dB"
                },
                {
                    "tag": "frameRate",
                    "slider": "frameRateSlider",
                    "first": 40,
                    "firstSent": 40,
                    "last": 20,
                    "lastSent": 20,
                    "text": "20장 (최대 70)"
                }
            ];
        }

        function test_shouldSendWhatASliderIsMovedTo(data) {
            start("camera-grid");
            const slider = find(data.slider);
            // The slider goes to the nearest of its steps, so only the calculation can make a difference.
            const isSent = value => Math.abs(getValues(grey)[data.tag] / value - 1) < 0.000001;

            press(slider);
            move(slider, data.first);
            waitFor(() => isSent(data.firstSent));
            verify(slider.pressed);

            move(slider, data.last);
            release(slider, data.last);
            waitFor(() => isSent(data.lastSent));
            waitFor(() => getTexts("settingsPanel").includes(data.text));
            save(`moved-${data.tag}`);
        }

        function test_shouldBelongToTheCameraOnWhichTheHandTookIt() {
            start("camera-grid");
            const slider = find("gainSlider");
            press(slider);
            move(slider, 15);
            waitFor(() => getValues(grey).gain > 14);

            // As when another camera is connected at that moment.
            desk.Select(color);
            compare(getTexts("settingsPanel").includes("빨강 24 · 파랑 94"), true);
            verify(slider.value > 14);
            move(slider, 10);
            waitFor(() => Math.abs(getValues(grey).gain - 10) < 0.2);
            release(slider, 10);

            compare(slider.value, 0);
            compare(getValues(color).gain, 0);
        }

        // A slider cuts a value off at the ends of its range, so it must get the range of a camera before its value.
        function test_shouldShowTheValuesOfEachCameraInItsOwnRange() {
            start("camera-dropped");
            const frameRate = find("frameRateSlider");
            const gain = find("gainSlider");
            const gains = new Map([[color, 20], [grey, 10]]);
            for (const [serial, value] of gains) {
                desk.Select(serial);
                mouseClick(gain, getPlace(gain, value));
                waitFor(() => Math.abs(getValues(serial).gain - value) < 0.1);
                gains.set(serial, getValues(serial).gain);
            }

            for (let round = 0; round < 3; ++round) {
                desk.Select(color);
                compare(frameRate.to, 8);
                compare(frameRate.value, 8);
                fuzzyCompare(gain.value, gains.get(color), 0.001);

                desk.Select(grey);
                compare(frameRate.to, 70);
                compare(frameRate.value, 12);
                fuzzyCompare(gain.value, gains.get(grey), 0.001);

                // A camera that is not connected has only a hint, and no range.
                desk.Select("SERIAL2");
                compare(gain.to, 0);
            }
        }

        function test_shouldGoBackToWhatTheCameraUses() {
            start("camera-grid");
            const slider = find("frameRateSlider");
            mouseClick(slider, getPlace(slider, 40));
            waitFor(() => getValues(grey).frameRate === 40);
            compare(slider.value, 40);

            click("loadButton");

            waitFor(() => getValues(grey).frameRate === 12);
            waitFor(() => slider.value === 12);
        }

        function test_shouldLeaveTheCameraAloneWhenNothingIsMoved() {
            start("camera-grid");
            const slider = find("frameRateSlider");

            press(slider);
            release(slider, slider.value);
            wait(200);
            compare(slider.value, 12);

            // The frame rate from before the connection comes back only when no person chose one.
            desk.Check(grey, false);
            waitFor(() => getValues(grey).frameRate === 70.78);
        }

        function test_shouldGiveWholeFrameRates() {
            start("camera-single");
            const slider = find("frameRateSlider");
            press(slider);

            for (let rate = 8; rate >= 1; --rate) {
                move(slider, rate);
                compare(desk.settings.frameRate, rate);
            }
            move(slider, 6);
            release(slider, 6);

            waitFor(() => getValues(color).frameRate === 6);
        }

        function test_shouldBeUsableWithTheArrowKeys_data() {
            return [
                {
                    "tag": "exposure",
                    "slider": "exposureSlider",
                    "sent": 8 * Math.pow(10, 0.025)
                },
                {
                    "tag": "gain",
                    "slider": "gainSlider",
                    "sent": 1
                },
                {
                    "tag": "frameRate",
                    "slider": "frameRateSlider",
                    "sent": 13
                }
            ];
        }

        function test_shouldBeUsableWithTheArrowKeys(data) {
            start("camera-grid");
            const slider = find(data.slider);
            slider.forceActiveFocus(Qt.TabFocusReason);

            keyClick(Qt.Key_Right);

            waitFor(() => Math.abs(getValues(grey)[data.tag] - data.sent) < 0.001);
        }

        function test_shouldLetGoWhenTheFocusLeavesDuringAKey() {
            start("camera-grid");
            const slider = find("gainSlider");
            slider.forceActiveFocus(Qt.TabFocusReason);
            keyPress(Qt.Key_Right);
            waitFor(() => getValues(grey).gain === 1);

            find("nameButton").forceActiveFocus();
            keyRelease(Qt.Key_Right);

            // A slider with a hand on it would still show the first camera.
            desk.Select(color);
            compare(slider.value, 0);
        }

        function test_shouldHaveNothingToMoveAtOneImagePerSecond() {
            start("camera-single");
            const slider = find("frameRateSlider");

            // As for a camera with an exposure time of a second.
            slider.to = 1;

            verify(!slider.enabled);
            compare(slider.value, 1);
            compare(slider.handle.x, 0);
            save("one-image-per-second");
        }

        function test_shouldAdjustTheWhiteBalance() {
            start("camera-single");

            click("balanceButton");

            waitFor(() => getTexts("settingsPanel").includes("빨강 30 · 파랑 90"));
            waitFor(() => find("balanceButton").text === "한 번 맞추기");
        }

        function test_shouldGiveUpAdjustingTheWhiteBalance() {
            start("camera-single");
            setup.cameraWorkspace.SetBalanceEnds(color, false);

            click("balanceButton");

            waitFor(() => find("balanceButton").text === "그만");
            verify(getTexts("settingsPanel").includes("맞추는 중"));
            verify(!getTexts("settingsPanel").includes("빨강 0 · 파랑 0"));
            compare(getEnabled(), ["exposureSlider", "gainSlider", "balanceButton", "frameRateSlider", "presetBox"]);
            save("balancing");

            click("balanceButton");

            waitFor(() => find("balanceButton").text === "한 번 맞추기");
            verify(getTexts("settingsPanel").includes("빨강 0 · 파랑 0"));
            waitFor(() => getEnabled().includes("loadButton") && getEnabled().includes("nameButton"));
        }

        function test_shouldShowHowBrightTheImageIs() {
            start("camera-single");
            const bars = setup.FindItems(side, "bar");
            compare(bars.length, 64);

            // Each bar stands for four levels.
            setup.cameraWorkspace.SendGrey(color, 41);
            compare(find("clipped").text, "0.0%");
            compare(find("clipped").color, Theme.ink);
            const highest = Math.max(...bars.map(bar => bar.height));
            compare(bars.filter(bar => bar.height === highest), [bars[10]]);
            verify(!Qt.colorEqual(bars[63].color, Theme.ng));

            setup.cameraWorkspace.SendGrey(color, 255);
            compare(find("clipped").text, "100.0%");
            compare(find("clipped").color, Theme.ng);
            compare(bars[63].height, highest);
            compare(bars[63].color, Theme.ng);
            verify(!Qt.colorEqual(bars[62].color, Theme.ng));
            save("clipped");

            // The same bars as before, because they change several times per second.
            compare(setup.FindItems(side, "bar"), bars);
            verify(bars[0].mapToItem(find("brightnessPanel"), 0, 0).x >= 13);
        }

        function test_shouldLoadTheChosenPreset() {
            start("camera-single");
            const box = find("presetBox");

            click("presetBox");
            tryVerify(() => box.popup.opened);
            save("choosing");
            mouseClick(setup.FindItems(box.popup, "preset")[1]);
            tryVerify(() => !box.popup.visible);
            compare(getValues(color).exposure, 9.5);
            verify(getTexts("presetPanel").includes("금속 부품 · 밝게"));

            click("loadButton");

            waitFor(() => getTexts("settingsPanel").includes("빨강 24 · 파랑 94"));
            compare(getValues(color), {
                "exposure": 16,
                "gain": 6,
                "frameRate": 1,
                "red": 24,
                "blue": 94
            });
            verify(getTexts("settingsPanel").includes("16 ms"));
            verify(getTexts("settingsPanel").includes("6.0 dB"));
        }

        function test_shouldTellThatThereIsNoPreset() {
            start("camera-grid");
            desk.Select(otherModel);

            compare(getTexts("presetPanel"), ["저장한 설정", "저장한 설정 없음", "불러오기", "이름 붙여 저장"]);
            compare(getEnabled(), ["exposureSlider", "gainSlider", "balanceButton", "frameRateSlider", "nameButton"]);
            save("no-preset");
        }

        // Open the window for saving, and get it.
        function openDialog() {
            click("nameButton");
            const dialog = findChild(side.presets, "presetDialog");
            tryVerify(() => dialog.opened);
            return dialog;
        }

        function type(dialog, name) {
            find("nameField", dialog).text = name;
        }

        function test_shouldOpenWithTheNameOfTheCamera() {
            start("camera-single");
            compare(side.presets.windowOpen, false);

            const dialog = openDialog();

            compare(side.presets.windowOpen, true);
            compare(setup.GetTexts(dialog), ["설정에 이름 붙여 저장", "이름", "12MP_1", "취소", "저장"]);
            verify(find("nameField", dialog).activeFocus);
            save("dialog", main);
        }

        function test_shouldNeedAName_data() {
            return [
                {
                    "tag": "nothing",
                    "name": "",
                    "enabled": false
                },
                {
                    "tag": "blanks",
                    "name": " \u00a0\u3000",
                    "enabled": false
                },
                {
                    "tag": "letter",
                    "name": "밤",
                    "enabled": true
                }
            ];
        }

        function test_shouldNeedAName(data) {
            start("camera-single");
            const dialog = openDialog();

            type(dialog, data.name);

            compare(find("saveButton", dialog).enabled, data.enabled);
            if (data.enabled)
                return;

            // The key does no more than the button.
            keyClick(Qt.Key_Return);
            compare(dialog.savingName, "");
        }

        function test_shouldSaveUnderTheNameWithoutTheBlanksAroundIt_data() {
            return [
                {
                    "tag": "button",
                    "save": dialog => click("saveButton", dialog)
                },
                {
                    "tag": "key",
                    "save": () => keyClick(Qt.Key_Return)
                }
            ];
        }

        function test_shouldSaveUnderTheNameWithoutTheBlanksAroundIt(data) {
            start("camera-single");
            const dialog = openDialog();
            type(dialog, " \u3000새  부품 ");

            data.save(dialog);

            waitFor(() => !dialog.visible);
            compare(side.presets.windowOpen, false);
            compare(desk.settings.presetNames, ["금속 부품 · 기본", "금속 부품 · 밝게", "새  부품"]);
            // What was saved last is what a person sees in the box.
            verify(getTexts("presetPanel").includes("새  부품"));
        }

        function test_shouldUseTheLetterThatIsStillBeingComposed() {
            start("camera-single");
            const dialog = openDialog();
            type(dialog, "");
            verify(!find("saveButton", dialog).enabled);

            setup.Compose(find("nameField", dialog), "밤");
            verify(find("saveButton", dialog).enabled);
            click("saveButton", dialog);

            waitFor(() => !dialog.visible);
            verify(desk.settings.presetNames.includes("밤"));
        }

        function test_shouldTellThatTheNameIsUsedAlready() {
            start("camera-single");
            const dialog = openDialog();
            const height = dialog.height;
            verify(!setup.GetTexts(dialog).includes(sameName));

            type(dialog, " 금속 부품 · 밝게 ");
            verify(setup.GetTexts(dialog).includes(sameName));
            save("dialog-same-name", main);
            compare(dialog.height, height);
            click("saveButton", dialog);
            waitFor(() => !dialog.visible);
            compare(desk.settings.presetNames, ["금속 부품 · 기본", "금속 부품 · 밝게"]);
            verify(getTexts("presetPanel").includes("금속 부품 · 밝게"));

            // Also for a name that only this window saved, which it still has when it opens again.
            openDialog();
            verify(!setup.GetTexts(dialog).includes(sameName));
            click("saveButton", dialog);
            waitFor(() => !dialog.visible);
            openDialog();
            verify(setup.GetTexts(dialog).includes("12MP_1"));
            verify(setup.GetTexts(dialog).includes(sameName));
        }

        function test_shouldShowWhyItWasNotSavedAndStayOpen() {
            start("camera-single");
            setup.cameraWorkspace.SetPresetsSavable(false);
            const dialog = openDialog();
            type(dialog, "새 부품");
            click("saveButton", dialog);

            waitFor(() => setup.GetTexts(dialog).includes(saveProblem));
            wait(100);
            verify(dialog.opened);
            compare(find("nameField", dialog).text, "새 부품");
            save("dialog-problem", main);

            // The next window knows nothing about it, until it has the same problem.
            click("cancelButton", dialog);
            verify(!dialog.visible);
            openDialog();
            verify(!setup.GetTexts(dialog).includes(saveProblem));
            click("saveButton", dialog);
            waitFor(() => setup.GetTexts(dialog).includes(saveProblem));

            setup.cameraWorkspace.SetPresetsSavable(true);
            click("saveButton", dialog);
            waitFor(() => !dialog.visible);
            compare(desk.settings.presetNames.length, 3);
        }

        function test_shouldCloseWithoutSaving_data() {
            return [
                {
                    "tag": "button",
                    "close": dialog => click("cancelButton", dialog)
                },
                {
                    "tag": "escape",
                    "close": () => keyClick(Qt.Key_Escape)
                },
                {
                    "tag": "another camera of the model",
                    "close": () => desk.Select("SERIAL7")
                },
                {
                    "tag": "another model",
                    "close": () => desk.Select(grey)
                }
            ];
        }

        function test_shouldCloseWithoutSaving(data) {
            start("camera-single");
            setup.cameraWorkspace.Connect(["SERIAL7"]);
            desk.Select(color);
            const dialog = openDialog();
            type(dialog, "새 부품");

            data.close(dialog);

            verify(!dialog.visible);
            wait(100);
            desk.Select(color);
            compare(desk.settings.presetNames.length, 2);
        }

        function test_shouldNotSaveWhenTheCameraIsLostMeanwhile() {
            start("camera-single");
            const dialog = openDialog();
            type(dialog, "새 부품");

            setup.cameraWorkspace.PullCable(color);

            verify(dialog.opened);
            verify(!find("saveButton", dialog).enabled);
            keyClick(Qt.Key_Return);
            compare(dialog.savingName, "");
            keyClick(Qt.Key_Escape);
            verify(!dialog.visible);
        }

        function test_shouldNotCloseByAPressBesideIt() {
            start("camera-single");
            const dialog = openDialog();

            mouseClick(main, 5, 5);

            verify(dialog.opened);
        }

        function test_shouldSaveOneAfterTheOther_data() {
            return [
                {
                    "tag": "saved",
                    "savable": true,
                    "names": ["금속 부품 · 기본", "금속 부품 · 밝게", "둘째", "첫째"]
                },
                {
                    "tag": "not saved",
                    "savable": false,
                    "names": ["금속 부품 · 기본", "금속 부품 · 밝게", "둘째"]
                }
            ];
        }

        function test_shouldSaveOneAfterTheOther(data) {
            start("camera-single");
            setup.cameraWorkspace.SetPresetsSavable(data.savable);
            const dialog = openDialog();

            // The answer can only come when this function waits.
            type(dialog, "첫째");
            dialog.save();
            dialog.close();
            dialog.open();
            type(dialog, "둘째");
            verify(!find("saveButton", dialog).enabled);

            // It is not for the window that is open now.
            waitFor(() => find("saveButton", dialog).enabled);
            verify(dialog.visible);
            verify(!setup.GetTexts(dialog).includes(saveProblem));

            setup.cameraWorkspace.SetPresetsSavable(true);
            click("saveButton", dialog);
            waitFor(() => !dialog.visible);
            compare(desk.settings.presetNames, data.names);
            verify(getTexts("presetPanel").includes("둘째"));
        }

        function test_shouldBeUsableWithTheKeyboardAlone() {
            start("camera-single");
            setup.cameraWorkspace.SetPresetsSavable(false);
            const dialog = openDialog();

            keyClick(Qt.Key_Tab);
            verify(find("cancelButton", dialog).visualFocus);
            keyClick(Qt.Key_Tab);
            verify(find("saveButton", dialog).visualFocus);
            keyClick(Qt.Key_Space);
            waitFor(() => setup.GetTexts(dialog).includes(saveProblem));

            // The window is ready for typing again, and shows it.
            verify(find("nameField", dialog).activeFocus);
            setup.cameraWorkspace.SetPresetsSavable(true);
            keyClick(Qt.Key_Return);
            waitFor(() => !dialog.visible);
        }

        function test_shouldNoLongerListenWhenItIsGone() {
            start("camera-single");
            const settings = desk.settings;
            side.destroy();
            tryVerify(() => !side);

            // A warning would fail this test.
            settings.PresetSaved();
        }

        function test_shouldShowAnyNameAsItWasTyped() {
            const name = "<b>굵게</b> " + "아주 긴 설정의 이름 ".repeat(6).trim();
            start("camera-single");
            const dialog = openDialog();
            type(dialog, name);
            save("dialog-long-name", main);
            click("saveButton", dialog);
            waitFor(() => !dialog.visible);

            const box = find("presetBox");
            compare(box.displayText, name);
            compare(box.contentItem.text, name);
            verify(box.contentItem.truncated);
            verify(getTexts("presetPanel").includes(name));
            click("presetBox");
            tryVerify(() => box.popup.opened);
            verify(setup.GetTexts(box.popup).includes(name));
            save("long-name");
        }
    }
}
