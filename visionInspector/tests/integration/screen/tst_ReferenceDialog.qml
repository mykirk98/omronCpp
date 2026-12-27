import QtQuick
import QtTest
import VisionInspector

// The window in its smallest size.
Rectangle {
    id: main

    color: "#f4f5f7"
    height: 800
    width: 1280

    ReferenceDialog {
        id: dialog

        liveMode: false
        reference: setup.reference
    }

    TestCase {
        name: "ReferenceDialog"
        when: windowShown

        function init() {
            dialog.liveMode = false;
            setup.ShowReference("");
            dialog.open();
            tryVerify(() => dialog.opened);
        }

        function cleanup() {
            setup.Continue();
            dialog.close();
            tryVerify(() => !setup.reference.creating);
        }

        function type(name) {
            findChild(dialog, "nameField").text = name;
        }

        function click(button) {
            const item = setup.FindItems(dialog, button)[0];
            verify(item, `${button} is not there`);
            // The items only move to their places when the next picture is drawn.
            waitForPolish(main.Window.window);
            mouseClick(item);
        }

        function canPressCreate() {
            const button = findChild(dialog, "createButton");
            return button.visible && button.enabled;
        }

        function shows(text) {
            return setup.GetTexts(dialog).includes(text);
        }

        // Start to make a reference, which then waits at the place that `hold` chooses.
        function startToCreate(hold) {
            setup.AddNuts("file:///images/nuts", 20);
            hold();
            type("금속 너트");
            dialog.selectFolder("file:///images/nuts");
            click("createButton");
        }

        function test_shouldOpenEmpty() {
            const texts = ["검사 기준 만들기", "이름", "정상 이미지 폴더", "· 40장 이상을 권합니다", "고르지 않음", "폴더 선택", "쓰는 모드", "데이터셋", "· 데이터셋 이미지를 검사할 때만 씁니다", "취소", "만들기"];
            compare(setup.GetTexts(dialog), texts);
            verify(findChild(dialog, "nameField").activeFocus);
            save("dialog-empty");

            type("금속 너트");
            dialog.selectFolder("file:///images/nuts");
            tryVerify(() => setup.reference.foundText !== "");
            dialog.close();
            dialog.open();

            compare(setup.GetTexts(dialog), texts);
        }

        function test_shouldTellTheModeThatTheReferenceIsFor() {
            dialog.liveMode = true;

            verify(shows("실시간 캡처"));
            verify(shows("· 카메라로 찍은 이미지를 검사할 때만 씁니다"));
        }

        function test_shouldNeedANameAndAFolder_data() {
            return [
                {
                    "tag": "nothing",
                    "name": "",
                    "folder": "",
                    "enabled": false
                },
                {
                    "tag": "no folder",
                    "name": "금속 너트",
                    "folder": "",
                    "enabled": false
                },
                {
                    "tag": "no name",
                    "name": "",
                    "folder": "file:///images/nuts",
                    "enabled": false
                },
                {
                    "tag": "only spaces",
                    "name": "  ",
                    "folder": "file:///images/nuts",
                    "enabled": false
                },
                {
                    "tag": "both",
                    "name": "너",
                    "folder": "file:///images/nuts",
                    "enabled": true
                }
            ];
        }

        function test_shouldNeedANameAndAFolder(data) {
            setup.AddBrokenImages("file:///images/nuts", 20);
            setup.HoldAfterReads(0);
            type(data.name);
            if (data.folder !== "")
                dialog.selectFolder(data.folder);

            compare(canPressCreate(), data.enabled);
            click("createButton");
            compare(setup.reference.creating, data.enabled);
        }

        function test_shouldUseTheLetterThatIsStillBeingComposed() {
            setup.AddNuts("file:///images/nuts", 20);
            dialog.selectFolder("file:///images/nuts");
            verify(!canPressCreate());

            setup.Compose(findChild(dialog, "nameField"), "너");
            verify(canPressCreate());
            click("createButton");

            tryVerify(() => setup.reference.exists, 20000);
            compare(setup.reference.name, "너");
        }

        function test_shouldShowThePathOfTheFolder() {
            // The window for choosing a folder gives the address with these codes.
            dialog.selectFolder("file:///images/%EA%B8%88%EC%86%8D%20%EB%84%88%ED%8A%B8%20%231%20(50%25)%3F%20%3Cb%3E");

            verify(shows("/images/금속 너트 #1 (50%)? <b>"));
        }

        function test_shouldTellHowManyImagesTheFolderHas() {
            setup.AddBrokenImages("file:///images/220", 220);
            setup.AddBrokenImages("file:///home/inspector/Datasets/mvtec_ad/a_product_with_many_images/train/good", 391);
            waitForPolish(main.Window.window);
            const height = dialog.height;

            type("금속 너트");
            dialog.selectFolder("file:///images/220");
            tryVerify(() => shows("정상 이미지 220장을 찾았습니다."));
            verify(shows("· 40장 이상을 권합니다"));
            save("dialog-folder");
            compare(dialog.height, height);

            dialog.selectFolder("file:///home/inspector/Datasets/mvtec_ad/a_product_with_many_images/train/good");
            tryVerify(() => shows("정상 이미지 391장을 찾았습니다. 그 가운데 300장을 고르게 골라 씁니다."));
            verify(shows("· 40장 이상을 권합니다"));
            save("dialog-many-images");
        }

        function test_shouldShowHowManyImagesWereHandledAndThenThatItCalculates() {
            setup.AddBrokenImages("file:///images/220", 220);
            type("금속 너트");
            dialog.selectFolder("file:///images/220");
            setup.HoldAfterReads(110);
            click("createButton");

            tryVerify(() => shows("55 / 220"));
            // Nothing is left to change or to press but the cancel button.
            compare(setup.GetTexts(dialog), ["검사 기준을 만드는 중", "55 / 220", "취소"]);
            const bar = findChild(dialog, "bar");
            fuzzyCompare(bar.width, bar.parent.width / 4, 0.01);
            save("dialog-creating");
        }

        function test_shouldTellThatOnlyTheCalculationIsLeft() {
            startToCreate(() => setup.HoldBeforeCalculation());

            tryVerify(() => shows("계산하는 중"), 20000);
            compare(setup.GetTexts(dialog), ["검사 기준을 만드는 중", "계산하는 중", "취소"]);
            const bar = findChild(dialog, "bar");
            compare(bar.width, bar.parent.width);
            save("dialog-computing");
        }

        function test_shouldCloseWhenTheReferenceIsMade() {
            startToCreate(() => {});

            tryVerify(() => !dialog.visible, 20000);
            compare(setup.reference.name, "금속 너트");
        }

        function test_shouldRemoveTheSpacesAroundTheName() {
            setup.AddNuts("file:///images/nuts", 20);
            type("  금속  너트 ");
            dialog.selectFolder("file:///images/nuts");
            click("createButton");

            tryVerify(() => setup.reference.exists, 20000);
            compare(setup.reference.name, "금속  너트");
        }

        function test_shouldShowTheProblemAndStayOpen() {
            setup.AddBrokenImages("file:///images/19", 19);
            type("금속 너트");
            dialog.selectFolder("file:///images/19");
            tryVerify(() => setup.reference.foundText !== "");
            click("createButton");

            tryVerify(() => shows("정상 이미지가 20장 이상 필요합니다. 이 폴더에서 쓸 수 있는 이미지는 0장입니다."));
            wait(100);
            verify(dialog.opened);
            // The person can choose another folder and try again.
            verify(shows("/images/19"));
            compare(findChild(dialog, "nameField").text, "금속 너트");
            verify(canPressCreate());
            save("dialog-problem");

            setup.AddNuts("file:///images/nuts", 20);
            dialog.selectFolder("file:///images/nuts");
            verify(!shows("정상 이미지가 20장 이상 필요합니다. 이 폴더에서 쓸 수 있는 이미지는 0장입니다."));
            click("createButton");
            tryVerify(() => !dialog.visible, 20000);
        }

        function test_shouldCloseAtOnceWhileNothingIsMade_data() {
            return [
                {
                    "tag": "button",
                    "cancel": () => click("cancelButton")
                },
                {
                    "tag": "escape",
                    "cancel": () => keyClick(Qt.Key_Escape)
                }
            ];
        }

        function test_shouldCloseAtOnceWhileNothingIsMade(data) {
            setup.AddBrokenImages("file:///images/220", 220);
            dialog.selectFolder("file:///images/220");
            tryVerify(() => setup.reference.foundText !== "");

            data.cancel();

            verify(!dialog.visible);
            // The counting is over as well.
            compare(setup.reference.foundText, "");
        }

        function test_shouldStayOpenUntilTheCancelledCreationHasEnded_data() {
            return test_shouldCloseAtOnceWhileNothingIsMade_data();
        }

        function test_shouldStayOpenUntilTheCancelledCreationHasEnded(data) {
            startToCreate(() => setup.HoldAfterReads(10));
            tryVerify(() => shows("5 / 20"), 20000);

            data.cancel();
            wait(100);
            verify(dialog.opened);
            verify(setup.reference.creating);
            setup.Continue();

            tryVerify(() => !dialog.visible);
            verify(!setup.reference.creating);
            verify(!setup.reference.exists);
        }

        function test_shouldShowAnUnexpectedErrorEvenAfterTheCancel() {
            const problem = "예상하지 못한 오류로 검사 기준을 만들지 못했습니다. 자세한 내용은 로그 파일에 있습니다: /home/inspector/Documents/VisionInspector/logs/2026-12-28-01.log";
            startToCreate(() => setup.HoldAfterReads(10));
            tryVerify(() => shows("5 / 20"), 20000);

            click("cancelButton");
            setup.Fail();

            tryVerify(() => shows(problem));
            wait(100);
            verify(dialog.opened);
            // The number of images is gone since the cancel, so the folder has to be chosen again.
            compare(setup.reference.foundText, "");
            verify(shows("고르지 않음"));
            verify(!canPressCreate());
            save("dialog-unexpected-error");

            // It is gone when the window opens again.
            click("cancelButton");
            verify(!dialog.visible);
            dialog.open();
            verify(!shows(problem));
        }

        function test_shouldKeepALongNameInItsField() {
            type("금속너트".repeat(20));

            save("dialog-long-name");
            const field = findChild(dialog, "nameField");
            const corner = field.mapToItem(main, 0, 0);
            const shot = grabImage(main);
            for (let x = corner.x - 20; x < corner.x; ++x) {
                for (let y = corner.y; y < corner.y + field.height; ++y)
                    compare(shot.pixel(x, y), Theme.panel, `${x}, ${y}`);
            }
        }

        function test_shouldGiveTheKeysToTheCancelButtonWhileItIsMade() {
            startToCreate(() => setup.HoldAfterReads(0));
            const field = findChild(dialog, "nameField");
            const cancelButton = findChild(dialog, "cancelButton");

            verify(cancelButton.activeFocus);
            // A person who uses the mouse sees no ring.
            verify(!cancelButton.visualFocus);
            keyClick(Qt.Key_A);
            compare(field.text, "금속 너트");

            // The window that shows a problem is ready for typing again.
            setup.Fail();
            tryVerify(() => !setup.reference.creating);
            verify(field.activeFocus);
        }

        function test_shouldBeUsableWithTheKeyboardAlone() {
            setup.AddBrokenImages("file:///images/nuts", 20);
            setup.HoldAfterReads(0);
            type("금속 너트");
            dialog.selectFolder("file:///images/nuts");
            const buttons = ["folderButton", "cancelButton", "createButton"].map(name => findChild(dialog, name));

            // Each button shows that the next key is for it.
            for (const button of buttons) {
                verify(!button.visualFocus);
                keyClick(Qt.Key_Tab);
                verify(button.visualFocus);
                const ring = button.mapToItem(main, -2, button.height / 2);
                compare(grabImage(main).pixel(ring.x, ring.y), Theme.accent);
                save(`dialog-keyboard-${button.objectName}`);
            }

            keyClick(Qt.Key_Space);
            verify(setup.reference.creating);
            verify(findChild(dialog, "cancelButton").visualFocus);
            keyClick(Qt.Key_Space);
            setup.Continue();
            tryVerify(() => !dialog.visible);
        }

        function test_shouldNotCloseByAPressBesideIt() {
            mouseClick(main, 5, 5);

            verify(dialog.opened);
        }

        function save(name) {
            wait(100);
            grabImage(main).save(`${setup.screenshotFolder}/${name}.png`);
        }
    }
}
