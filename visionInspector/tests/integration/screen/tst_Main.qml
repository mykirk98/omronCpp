import QtQuick
import QtQuick.Controls.Basic
import QtTest
import VisionInspector

// The whole window, with the program behind it as a person starts it. Only its files are made up.
Item {
    id: root

    // Where the first capture of a program saves its images.
    readonly property string captureFolder: "/captures/2026-12-27_12-40-00/2MP_1"
    readonly property string folder: "/images/너트 #1/test"
    property Main window: null

    height: 100
    width: 100

    Component {
        id: mainWindow

        Main {}
    }

    Component {
        id: workspaceSwitch

        WorkspaceSwitch {}
    }

    TestCase {
        id: testCase

        name: "Main"
        when: windowShown

        function initTestCase() {
            setup.AddTestImages(getAddress(root.folder));
        }

        function init() {
            setup.SetReadDelay(0);
            setup.SetCameras(["2MP_1", "12MP_2"]);
        }

        function cleanup() {
            // The inspection must not wait while the next program starts.
            setup.Continue();
            testCase.parent = root;
            root.window = null;
        }

        function getAddress(folder) {
            return Qt.url("file://" + folder.split("/").map(encodeURIComponent).join("/"));
        }

        // Wait for something that a job of the program does. A busy computer may take long for it.
        function waitFor(condition) {
            tryVerify(condition, 30000);
        }

        // Start the program, with the folder and the references that a person used the last time.
        function start(folder, reference, cameraSdk = false, liveReference = "") {
            root.window = createTemporaryObject(mainWindow, null, setup.StartProgram(folder === "" ? "" : getAddress(folder), reference, cameraSdk, liveReference));
            root.window.width = 1280;
            root.window.height = 800;
            waitFor(() => root.window.inspector.datasetFolder !== "" || root.window.inspector.statusText !== "");
            compare(root.window.reference.name, reference);
        }

        // Start an inspection that waits after some images, while it reads the next one.
        function inspectSome(count) {
            setup.HoldAfterReads(count);
            click("startButton");
            waitFor(() => setup.IsWaiting() && shows(`${count} / 17`));
        }

        function inspectAll() {
            click("startButton");
            waitFor(() => !root.window.inspector.inspecting);
        }

        function find(name) {
            const items = setup.FindItems(root.window.contentItem, name);
            compare(items.length, 1, name);
            return items[0];
        }

        function click(name) {
            // The items only move to their places when the next picture is drawn.
            waitForPolish(root.window);
            mouseClick(find(name));
        }

        function shows(text) {
            return setup.GetTexts(root.window.contentItem).includes(text);
        }

        // Count the places in the window that show a text.
        function countTexts(text) {
            return setup.GetTexts(root.window.contentItem).filter(shown => shown === text).length;
        }

        // Change to the live mode and wait until the search for cameras has ended.
        function enterLiveMode() {
            click("liveButton");
            waitFor(() => !root.window.cameras.searching);
        }

        // List what can be pressed besides the images.
        function getEnabled() {
            return ["datasetButton", "liveButton", "folderButton", "cameraBox", "findButton", "startButton", "stopButton", "saveButton", "sensitivitySlider", "reinspectButton", "createButton"].filter(name => setup.FindItems(root.window.contentItem, name).some(button => button.enabled));
        }

        // The pictures are for a person to look at.
        function save(name) {
            waitForPolish(root.window);
            waitFor(() => !isLoading(root.window.contentItem));
            grabImage(root.window.contentItem).save(`${setup.screenshotFolder}/main-${name}.png`);
        }

        function isLoading(item) {
            return item.status === Image.Loading || Array.from(item.children).some(isLoading);
        }

        function test_shouldAskForAFolderAtTheFirstStart() {
            start("", "");

            compare(getEnabled(), ["datasetButton", "folderButton", "sensitivitySlider", "createButton"]);
            verify(shows("고르지 않음"));
            verify(shows("이미지 0장 · 검사함 0장"));
            verify(shows("이미지 폴더를 고르면 시작할 수 있습니다."));
            compare(setup.FindItems(root.window.contentItem, "noticeButton").length, 0);
            save("first-start");
        }

        function test_shouldTellWhyThereIsNoLiveMode() {
            start("", "");

            verify(setup.GetTexts(find("topBar")).includes("카메라 SDK가 없습니다"));
            verify(!find("liveButton").enabled);
        }

        function test_shouldChangeTheWorkspaceAtTheTopOfTheWindow() {
            start(root.folder, "금속 너트", true);
            inspectAll();
            compare(root.window.title, "VisionInspector");
            compare(setup.GetTexts(find("workspaceSwitch")), ["카메라", "검사"]);
            verify(!root.window.workspace.camera);
            verify(find("inspectWorkspaceButton").selected);
            verify(!find("cameraWorkspaceButton").selected);
            save("inspect-workspace");

            click("cameraWorkspaceButton");
            verify(root.window.workspace.camera);
            verify(find("cameraWorkspaceButton").selected);
            verify(!find("inspectWorkspaceButton").selected);
            // This program has nothing to show there. See tst_CameraWorkspace.qml for one that does.
            compare(setup.GetTexts(root.window.contentItem), ["카메라", "검사"]);
            waitFor(() => root.window.cameras.names.length === 2);

            click("inspectWorkspaceButton");
            verify(!root.window.workspace.camera);
            verify(shows(root.folder));
            verify(shows("검사를 마쳤습니다."));
        }

        // Let the program get the keys, which go to the window that has the test in it.
        function typeInWindow() {
            testCase.parent = root.window.contentItem;
            root.window.requestActivate();
            tryVerify(() => root.window.active);
        }

        function test_shouldNotTypeIntoTheWorkspaceThatIsHidden() {
            start(root.folder, "금속 너트", true);
            typeInWindow();
            find("startButton").forceActiveFocus(Qt.TabFocusReason);

            click("cameraWorkspaceButton");
            keyClick(Qt.Key_Space);
            verify(!root.window.inspector.inspecting);

            // The keys are for the same button again when it is there again.
            click("inspectWorkspaceButton");
            keyClick(Qt.Key_Space);
            verify(root.window.inspector.inspecting);
        }

        function test_shouldAskBeforeItStopsAnInspectionThatIsHidden() {
            start(root.folder, "금속 너트", true);
            const dialog = findChild(root.window, "quitDialog");
            inspectSome(3);
            click("cameraWorkspaceButton");
            typeInWindow();

            root.window.close();
            tryVerify(() => dialog.opened);
            click("keepButton");
            tryVerify(() => !dialog.visible);
            verify(root.window.inspector.inspecting);

            root.window.close();
            tryVerify(() => dialog.opened);
            keyClick(Qt.Key_Escape);
            tryVerify(() => !dialog.visible);

            root.window.close();
            tryVerify(() => dialog.opened);
            keyClick(Qt.Key_Tab);
            verify(find("quitButton").activeFocus);
            keyClick(Qt.Key_Space);
            tryVerify(() => !dialog.visible);
            setup.Continue();
            waitFor(() => !root.window.visible);
        }

        function test_shouldTellWhyThereIsNoCameraWorkspace() {
            start("", "");

            compare(setup.GetTexts(find("workspaceSwitch")), ["카메라", "검사", "카메라 SDK가 없습니다"]);
            verify(!find("cameraWorkspaceButton").enabled);
            click("cameraWorkspaceButton");
            verify(!root.window.workspace.camera);
            compare(findChild(root.window, "cameraWorkspace"), null);
        }

        function test_shouldNotChangeTheWorkspaceBehindAnotherWindow_data() {
            return [
                {
                    "tag": "image folder",
                    "name": "imageFolderDialog",
                    "open": () => click("folderButton")
                },
                {
                    "tag": "reference",
                    "name": "referenceDialog",
                    "open": () => click("createButton")
                },
                {
                    "tag": "question whether to quit",
                    "name": "quitDialog",
                    "open": () => {
                        inspectSome(3);
                        root.window.close();
                    }
                }
            ];
        }

        function test_shouldNotChangeTheWorkspaceBehindAnotherWindow(data) {
            const buttons = ["cameraWorkspaceButton", "inspectWorkspaceButton"];
            start(root.folder, "금속 너트", true);
            const dialog = findChild(root.window, data.name);
            verify(buttons.every(name => find(name).enabled));

            data.open();
            tryVerify(() => dialog.visible);
            verify(!buttons.some(name => find(name).enabled));

            dialog.close();
            tryVerify(() => !dialog.visible);
            verify(buttons.every(name => find(name).enabled));
        }

        function test_shouldTellAboutANoticeOfTheInspectionInTheOtherWorkspace() {
            start(root.folder, "금속 너트", true);
            inspectAll();
            verify(shows("알림"));
            compare(setup.FindItems(root.window.contentItem, "noticeDot").length, 0);

            click("cameraWorkspaceButton");
            compare(setup.FindItems(root.window.contentItem, "noticeDot").length, 1);
        }

        function test_shouldShowADotOnlyForANoticeThatIsNotOnTheScreen_data() {
            return [
                {
                    "tag": "camera workspace",
                    "camera": true,
                    "with": "inspectWorkspaceButton",
                    "without": "cameraWorkspaceButton"
                },
                {
                    "tag": "inspection",
                    "camera": false,
                    "with": "cameraWorkspaceButton",
                    "without": "inspectWorkspaceButton"
                }
            ];
        }

        function test_shouldShowADotOnlyForANoticeThatIsNotOnTheScreen(data) {
            start("", "", true);
            root.window.workspace.Show(data.camera);
            const bar = createTemporaryObject(workspaceSwitch, root, {
                "workspace": root.window.workspace,
                "cameraNotice": true,
                "inspectNotice": true
            });
            const countDots = name => setup.FindItems(findChild(bar, name), "noticeDot").length;

            compare(countDots(data.with), 1);
            compare(countDots(data.without), 0);

            bar.cameraNotice = false;
            bar.inspectNotice = false;
            compare(countDots(data.with), 0);
        }

        function test_shouldShowOnlyWhatIsAboutTheMode() {
            start(root.folder, "금속 너트", true);
            verify(!shows("카메라 SDK가 없습니다"));
            inspectAll();
            // The notice about the image that could not be read is about this list only.
            compare(setup.FindItems(root.window.contentItem, "noticeButton").length, 1);
            root.window.selection.Select(2);

            enterLiveMode();

            verify(root.window.inspector.liveMode);
            for (const name of ["path", "folderButton", "noticeButton", "tile"])
                compare(setup.FindItems(root.window.contentItem, name).length, 0, name);
            verify(!shows("이미지 폴더"));
            compare(setup.GetTexts(find("light")), ["가상 조명", "꺼짐"]);
            verify(shows("검사 기준 · 실시간 캡처 모드용"));
            verify(shows("없음 · 이 모드에서는 판정하지 않습니다"));
            verify(!shows("금속 너트"));
            verify(!shows("검사를 마쳤습니다."));
            // Below the images and in the status line.
            compare(countTexts("찍은 이미지 0장"), 2);
            verify(shows("정답을 알 수 없어 비율은 계산하지 않습니다"));
            verify(!shows("불량을 잡은 비율"));
            save("live-first");

            click("datasetButton");

            verify(!root.window.inspector.liveMode);
            for (const name of ["cameraBox", "findButton"])
                compare(setup.FindItems(root.window.contentItem, name).length, 0, name);
            // Only the button of the camera workspace is still called so.
            compare(countTexts("카메라"), 1);
            verify(!shows("카메라 2대를 찾았습니다."));
            verify(shows(root.folder));
            verify(shows("검사 기준 · 데이터셋 모드용"));
            verify(shows("금속 너트"));
            verify(shows("이미지 17장 · 검사함 17장 · OK 7 · NG 9 · 읽지 못함 1"));
            verify(shows("89% (8/9)"));
            verify(shows("17 / 17"));
            compare(setup.FindItems(root.window.contentItem, "tile").length, 17);
            compare(root.window.selection.index, 16);
            compare(setup.GetTexts(find("light")), ["조명", "쓰지 않음"]);
            save("dataset-again");
        }

        function test_shouldLetAPersonChooseAmongTheCamerasThatItFinds() {
            start(root.folder, "", true);
            setup.HoldSearch();
            click("liveButton");
            waitFor(() => setup.IsWaiting());
            // The button of the camera workspace, and what is before the box for a camera.
            compare(countTexts("카메라"), 2);
            verify(shows("카메라를 찾는 중"));
            verify(shows("찍은 이미지가 없습니다"));
            verify(shows("카메라를 찾으면 여기에 찍은 이미지가 나옵니다."));
            verify(shows("찍은 이미지가 여기에 차례로 쌓입니다."));
            compare(getEnabled(), ["datasetButton", "liveButton", "sensitivitySlider", "createButton"]);
            save("live-searching");

            setup.Continue();
            waitFor(() => shows("카메라 2대를 찾았습니다."));
            verify(!shows("카메라를 찾는 중"));
            verify(shows("「시작」을 누르면 한 장씩 찍어 검사합니다."));
            compare(getEnabled(), ["datasetButton", "liveButton", "cameraBox", "findButton", "startButton", "sensitivitySlider", "createButton"]);
            compare(find("cameraBox").displayText, "2MP_1");
            save("live-found");

            chooseCamera(1);
            compare(find("cameraBox").displayText, "12MP_2");
            compare(root.window.cameras.selectedIndex, 1);

            // The camera that was used last is not the first one of the list.
            setup.HoldSearch();
            click("findButton");
            verify(shows("카메라를 찾는 중"));
            setup.Continue();
            waitFor(() => !root.window.cameras.searching);
            compare(find("cameraBox").displayText, "12MP_2");
        }

        // Choose a camera with the mouse.
        function chooseCamera(index) {
            const box = find("cameraBox");
            click("cameraBox");
            tryVerify(() => box.popup.opened);
            save("live-choosing");
            mouseClick(setup.FindItems(box.popup, "camera")[index]);
            tryVerify(() => !box.popup.visible);
        }

        function test_shouldSearchAgainWithTheButtonOfTheNotice() {
            setup.SetCameras([]);
            start(root.folder, "", true);

            enterLiveMode();
            verify(shows("오류"));
            verify(shows("찾은 카메라 없음"));
            verify(shows("카메라가 없습니다"));
            verify(shows("카메라를 찾으면 여기에 찍은 이미지가 나옵니다."));
            verify(!shows("카메라 2대를 찾았습니다."));
            compare(getEnabled(), ["datasetButton", "liveButton", "findButton", "sensitivitySlider", "createButton"]);
            save("live-no-camera");

            setup.SetCameras(["2MP_1"]);
            click("noticeButton");
            waitFor(() => shows("카메라 1대를 찾았습니다."));
            compare(setup.FindItems(root.window.contentItem, "noticeButton").length, 0);
        }

        function test_shouldInspectAFolderDuringTheSearch() {
            setup.SetCameras([]);
            start(root.folder, "금속 너트", true);
            setup.HoldSearch();
            click("liveButton");
            waitFor(() => setup.IsWaiting());

            click("datasetButton");
            inspectAll();
            verify(root.window.cameras.searching);
            verify(shows("17 / 17"));

            setup.Continue();
            waitFor(() => !root.window.cameras.searching);
            verify(shows("검사를 마쳤습니다."));
            verify(shows("이미지 1장을 읽지 못해 건너뛰었습니다. 나머지 16장은 검사했습니다."));
        }

        function test_shouldCaptureUntilAPersonStopsIt() {
            setup.AddCaptures(root.captureFolder, 12);
            start(root.folder, "", true, "금속 너트 (카메라)");
            enterLiveMode();

            setup.HoldConnection();
            click("startButton");
            waitFor(() => setup.IsWaiting());
            compare(getEnabled(), ["stopButton"]);
            verify(shows("카메라에 연결하는 중"));
            compare(setup.GetTexts(find("light")), ["가상 조명", "꺼짐"]);
            save("live-connecting");

            setup.HoldAfterImages(6);
            waitFor(() => setup.IsWaiting() && shows("찍은 이미지 6장 · OK 4 · NG 2"));
            compare(getEnabled(), ["stopButton"]);
            verify(shows(`촬영 중 · 이미지 저장: ${root.captureFolder}`));
            compare(setup.GetTexts(find("light")), ["가상 조명", "켜짐"]);
            verify(shows("2MP_1 · SERIAL0-6.bmp · 12:40:00"));
            save("live-capturing");

            mouseClick(setup.FindItems(root.window.contentItem, "tile")[1]);
            click("stopButton");
            setup.Continue();
            waitFor(() => !root.window.inspector.inspecting);
            compare(getEnabled(), ["datasetButton", "liveButton", "cameraBox", "findButton", "startButton", "saveButton", "sensitivitySlider", "reinspectButton", "createButton"]);
            verify(shows(`멈췄습니다. 이미지 저장: ${root.captureFolder}`));
            compare(setup.GetTexts(find("light")), ["가상 조명", "꺼짐"]);
            verify(shows("찍은 이미지 7장 · OK 5 · NG 2"));
            verify(shows("2MP_1 · SERIAL0-2.bmp · 12:40:00"));
            save("live-stopped");
        }

        function test_shouldTellThatNoImageCame() {
            setup.AddCaptures(root.captureFolder, 3);
            start(root.folder, "", true);
            enterLiveMode();

            click("startButton");
            waitFor(() => shows("오류"));

            verify(shows("카메라에서 이미지가 오지 않았습니다. 5초 동안 기다린 뒤 검사를 멈췄습니다. 그때까지 찍은 이미지 3장은 남아 있습니다."));
            verify(shows("찍은 이미지 3장 · 판정 안 함 3"));
            verify(!root.window.inspector.inspecting);
            save("live-no-image");
        }

        function test_shouldNotChangeTheModeDuringAnInspection() {
            start(root.folder, "금속 너트", true);
            inspectSome(3);

            verify(!find("datasetButton").enabled);
            verify(!find("liveButton").enabled);
        }

        function test_shouldGoOnWithTheFolderOfTheLastTime() {
            start(root.folder, "금속 너트");

            compare(getEnabled(), ["datasetButton", "folderButton", "startButton", "sensitivitySlider", "createButton"]);
            verify(shows(root.folder));
            verify(shows("이미지 17장 · 검사함 0장"));
            compare(findChild(root.window, "imageFolderDialog").currentFolder.toString(), getAddress(root.folder).toString());
            save("folder-selected");
        }

        function test_shouldSelectAnImageFolder() {
            start("", "");
            const dialog = findChild(root.window, "imageFolderDialog");
            compare(dialog.currentFolder.toString(), "");

            // Without a screen, Qt draws the window for choosing a folder itself.
            click("folderButton");
            tryVerify(() => dialog.visible);
            dialog.selectedFolder = getAddress(root.folder);
            dialog.accept();
            tryVerify(() => !dialog.visible);

            waitFor(() => root.window.inspector.canStart);
            verify(shows(root.folder));
            verify(shows("이미지 17장을 찾았습니다."));
        }

        function test_shouldLetAPersonReplaceAMissingFolder() {
            start("/images/gone", "");
            const dialog = findChild(root.window, "imageFolderDialog");
            verify(shows("마지막에 쓴 이미지 폴더를 찾지 못했습니다: /images/gone"));

            click("noticeButton");

            tryVerify(() => dialog.visible);
            dialog.reject();
            tryVerify(() => !dialog.visible);
            verify(!root.window.inspector.canStart);
        }

        function test_shouldTellAboutTheLight_data() {
            return [
                {
                    "tag": "dataset mode",
                    "live": false,
                    "text": "데이터셋 모드에서는 조명을 쓰지 않습니다"
                },
                {
                    "tag": "live mode",
                    "live": true,
                    "text": "가상 조명은 장비로 아무것도 보내지 않고, 받은 요청을 기록합니다"
                }
            ];
        }

        function test_shouldTellAboutTheLight(data) {
            start("", "", true);
            if (data.live)
                enterLiveMode();
            waitForPolish(root.window);
            const light = find("light");

            mouseMove(light);

            tryVerify(() => light.ToolTip.toolTip.opened);
            compare(light.ToolTip.toolTip.text, data.text);
        }

        function test_shouldInspectUntilAPersonStopsIt() {
            start(root.folder, "금속 너트");

            inspectSome(6);
            compare(getEnabled(), ["stopButton"]);
            verify(shows("검사 중"));
            save("inspecting");

            mouseClick(setup.FindItems(root.window.contentItem, "tile")[1]);
            compare(root.window.selection.index, 1);

            click("stopButton");
            setup.Continue();
            waitFor(() => !root.window.inspector.inspecting);
            compare(getEnabled(), ["datasetButton", "folderButton", "startButton", "saveButton", "sensitivitySlider", "reinspectButton", "createButton"]);
            verify(shows("7 / 17"));
        }

        function test_shouldShowTheResultsOfTheInspection() {
            start(root.folder, "금속 너트");

            inspectAll();

            verify(shows("이미지 17장 · 검사함 17장 · OK 7 · NG 9 · 읽지 못함 1"));
            const texts = setup.GetTexts(root.window.contentItem);
            compare(texts[texts.indexOf("불량을 잡은 비율") + 1], "89% (8/9)");
            compare(texts[texts.indexOf("정상을 불량으로 잘못 본 비율") + 1], "14% (1/7)");
            verify(shows("검사를 마쳤습니다."));
            verify(shows("17 / 17"));
            root.window.selection.Select(2);
            save("inspected");
        }

        function test_shouldShowOneNoticeUntilItsButtonIsPressed() {
            start(root.folder, "금속 너트");
            inspectAll();
            verify(shows("알림"));
            verify(shows("이미지 1장을 읽지 못해 건너뛰었습니다. 나머지 16장은 검사했습니다."));
            save("notice");

            click("noticeButton");
            compare(setup.FindItems(root.window.contentItem, "noticeButton").length, 0);
            compare(root.window.selection.index, 13);
            save("unreadable");

            setup.SetResultFolder("/home/inspector/Documents/VisionInspector/results", false);
            click("saveButton");
            waitFor(() => shows("오류"));
            verify(shows("결과를 저장하지 못했습니다. 디스크의 남은 공간과 /home/inspector/Documents/VisionInspector/results에 쓸 수 있는지 확인해 주세요."));
            save("error");

            setup.SetResultFolder("/home/inspector/Documents/VisionInspector/results", true);
            click("noticeButton");
            waitFor(() => shows("결과를 저장했습니다: /home/inspector/Documents/VisionInspector/results/2026-12-27_12-40-00.csv"));
            compare(setup.FindItems(root.window.contentItem, "noticeButton").length, 0);
        }

        function test_shouldNotJudgeWithoutAReference() {
            start(root.folder, "");

            inspectAll();

            compare(getEnabled(), ["datasetButton", "folderButton", "startButton", "saveButton", "sensitivitySlider", "createButton"]);
            verify(shows("이미지 17장 · 검사함 17장 · 판정 안 함 16 · 읽지 못함 1"));
            verify(shows("검사 기준이 없어 비율을 계산하지 않습니다"));
            verify(!shows("불량을 잡은 비율"));
            verify(!shows("정상을 불량으로 잘못 본 비율"));
            // A defect that nobody judged was not missed.
            root.window.selection.Select(0);
            verify(!shows("놓침"));
            verify(!shows("불량을 놓쳤습니다"));
            save("no-reference");
        }

        function test_shouldJudgeAgainWithAnotherSensitivity() {
            start(root.folder, "금속 너트");
            compare(find("level").text, "5");
            inspectSome(3);
            click("stopButton");
            setup.Continue();
            waitFor(() => !root.window.inspector.inspecting);

            const slider = find("sensitivitySlider");
            mouseClick(slider, slider.width - 1);
            compare(root.window.inspector.sensitivity, 10);
            compare(find("level").text, "10");
            mouseClick(slider, 1);
            compare(root.window.inspector.sensitivity, 1);
            verify(shows("민감도 1 · 「다시 검사」를 누르면 지금 목록을 판정합니다."));

            click("reinspectButton");
            waitFor(() => shows("4장을 다시 검사했습니다 · 민감도 1"));
        }

        function test_shouldOpenTheWindowForAReference() {
            start("", "");

            click("createButton");

            const dialog = findChild(root.window, "referenceDialog");
            tryVerify(() => dialog.opened);
            save("reference-dialog");
            dialog.close();
            tryVerify(() => !dialog.visible);

            // As the button of a notice does.
            root.window.inspector.ReferenceDialogRequested();
            tryVerify(() => dialog.opened);
        }

        // Tell whether nothing in front of a button, in whatever part of the window, and no edge of the window hides the button.
        function isInSight(button) {
            return isInFront(button, 1, 1) && isInFront(button, button.width - 1, button.height - 1);
        }

        // Tell whether an item is what a person sees at one of its points. At each step the front item there is either around the item or hides it.
        function isInFront(item, x, y) {
            let front = root.window.contentItem;
            while (front && front !== item) {
                const point = item.mapToItem(front, x, y);
                front = front.childAt(point.x, point.y);
            }
            return front === item;
        }

        // Every button is in sight, at least as wide as its text, and gets what the mouse presses.
        function checkButtons(names) {
            waitForPolish(root.window);
            for (const name of names) {
                const button = find(name);
                verify(isInSight(button), `${name} is in sight`);
                verify(button.width >= button.implicitWidth, `${name} shows its text`);
                if (!button.enabled)
                    continue;

                // The mouse leaves the button before it is released, so that the button does nothing.
                mousePress(button);
                verify(button.pressed, `${name} can be pressed`);
                mouseMove(button, button.width / 2, -20);
                mouseRelease(button, button.width / 2, -20);
            }
        }

        function test_shouldKeepEveryButtonInASmallWindow_data() {
            return [
                {
                    "tag": "1280x800",
                    "height": 800
                },
                {
                    "tag": "smallest",
                    "height": 760
                }
            ];
        }

        function test_shouldKeepEveryButtonInASmallWindow(data) {
            const long = "/<b>" + "a very long name ".repeat(30);
            start(root.folder, "이름이 아주 긴 검사 기준 ".repeat(10));
            compare(root.window.minimumWidth, 1280);
            compare(root.window.minimumHeight, 760);
            root.window.height = data.height;
            inspectSome(5);
            checkButtons(["stopButton"]);
            setup.Continue();
            waitFor(() => !root.window.inspector.inspecting);

            // The image with the most to tell, and the highest notice.
            root.window.selection.Select(0);
            verify(shows("외 2곳"));
            setup.SetResultFolder(long, false);
            click("saveButton");
            waitFor(() => shows("오류"));
            verify(shows(`결과를 저장하지 못했습니다. 디스크의 남은 공간과 ${long}에 쓸 수 있는지 확인해 주세요.`));
            compare(find("message").lineCount, 2);
            save(`full-${data.tag}`);

            checkButtons(["cameraWorkspaceButton", "inspectWorkspaceButton", "datasetButton", "liveButton", "folderButton", "startButton", "stopButton", "saveButton", "noticeButton", "sensitivitySlider", "reinspectButton", "createButton"]);
            const verdict = find("verdictArea");
            verify(verdict.height >= 200, `${verdict.height} of ${verdict.contentHeight} are left for the verdict`);
        }

        function test_shouldKeepEveryButtonOfTheLiveModeInASmallWindow_data() {
            return [
                {
                    "tag": "usual name",
                    "name": "MODEL-12345-POE (SERIAL1)"
                },
                {
                    "tag": "longest name",
                    "name": "MODEL-NAME-WITH-32-CHARACTERS-01 (SERIAL-NUMBER-16)"
                }
            ];
        }

        function test_shouldKeepEveryButtonOfTheLiveModeInASmallWindow(data) {
            setup.SetCameras(["1", data.name]);
            start(root.folder, "", true);
            enterLiveMode();
            const box = find("cameraBox");
            waitForPolish(root.window);
            const widthBefore = box.width;
            chooseCamera(1);

            checkButtons(["cameraWorkspaceButton", "inspectWorkspaceButton", "datasetButton", "liveButton", "findButton", "startButton", "stopButton", "saveButton", "sensitivitySlider", "createButton"]);
            verify(isInSight(box));
            compare(box.displayText, data.name);
            verify(shows(data.name));
            compare(box.contentItem.truncated, data.tag === "longest name");
            verify(box.width <= 300);
            // The buttons stay where they are when a person chooses another camera.
            compare(box.width, widthBefore);
            save(`live-${data.tag.replace(" ", "-")}`);

            // And while the light goes on and off.
            const lightWidth = find("light").width;
            setup.AddCaptures(`/captures/2026-12-27_12-40-00/${data.name}`, 1);
            setup.HoldAfterImages(0);
            click("startButton");
            waitFor(() => setup.IsWaiting() && shows("켜짐"));
            checkButtons(["datasetButton", "liveButton", "findButton", "startButton", "stopButton", "saveButton"]);
            compare(find("light").width, lightWidth);
            compare(box.width, widthBefore);
        }

        function test_shouldScrollAVerdictThatIsTooHigh() {
            start(root.folder, "금속 너트");
            root.window.height = root.window.minimumHeight;
            inspectAll();
            root.window.selection.Select(0);
            waitForPolish(root.window);
            const verdict = find("verdictArea");
            verify(verdict.contentHeight > verdict.height);

            mouseWheel(verdict, 100, 100, 0, -1200);
            tryVerify(() => verdict.atYEnd);
            verify(!verdict.atYBeginning);

            root.window.selection.Select(2);
            compare(verdict.contentY, 0);
        }

        function test_shouldGrow() {
            start(root.folder, "금속 너트");
            root.window.width = 1920;
            root.window.height = 1080;

            inspectAll();
            root.window.selection.Select(0);

            save("large");
            const verdict = find("verdictArea");
            compare(verdict.height, verdict.contentHeight);
        }

        function test_shouldShortenLongPaths() {
            const long = "/images/<b>" + "a very long name ".repeat(30);
            setup.AddTestImages(getAddress(long));
            // Without the camera SDK, the texts that tell so take some of the room for the path.
            start(long, "", true);
            inspectAll();
            setup.SetResultFolder(long, true);
            click("saveButton");
            waitFor(() => shows(`결과를 저장했습니다: ${long}/2026-12-27_12-40-00.csv`));
            waitForPolish(root.window);

            verify(shows(long));
            verify(find("path").truncated);
            compare(find("path").parent.width, 300);
            verify(find("status").truncated);
            const progress = find("progress");
            verify(progress.mapToItem(null, progress.width, 0).x <= 1280);
            save("long-paths");
        }

        function test_shouldCloseAtOnceWhenNothingRuns() {
            start(root.folder, "금속 너트");

            root.window.close();

            verify(!root.window.visible);
        }

        function test_shouldCloseAtOnceDuringASearch() {
            start(root.folder, "", true);
            setup.HoldSearch();
            click("liveButton");
            waitFor(() => setup.IsWaiting());

            root.window.close();

            verify(!root.window.visible);
            verify(root.window.cameras.searching);
        }

        function test_shouldAskBeforeItStopsAnInspection() {
            start(root.folder, "금속 너트");
            const dialog = findChild(root.window, "quitDialog");
            inspectSome(3);

            root.window.close();
            tryVerify(() => dialog.opened);
            verify(shows("검사를 멈추고 끌까요?"));
            save("quit-question");

            click("keepButton");
            tryVerify(() => !dialog.visible);
            verify(root.window.visible);
            verify(root.window.inspector.inspecting);
            setup.Continue();
            waitFor(() => shows("검사를 마쳤습니다."));
            verify(!dialog.visible);
            verify(root.window.visible);
        }

        function test_shouldTakeTheAnswerFromTheKeyboard() {
            start(root.folder, "금속 너트");
            const dialog = findChild(root.window, "quitDialog");
            inspectSome(3);
            typeInWindow();

            root.window.close();
            tryVerify(() => dialog.opened);
            keyClick(Qt.Key_Escape);
            tryVerify(() => !dialog.visible);
            verify(!root.window.inspector.quitPromptVisible);
            verify(root.window.inspector.inspecting);

            root.window.close();
            tryVerify(() => dialog.opened);
            verify(find("keepButton").activeFocus);
            keyClick(Qt.Key_Tab);
            verify(find("quitButton").activeFocus);
            keyClick(Qt.Key_Space);
            tryVerify(() => !dialog.visible);
            setup.Continue();
            waitFor(() => !root.window.visible);
        }

        function test_shouldCloseAfterTheImageThatIsInspected() {
            start(root.folder, "금속 너트");
            const dialog = findChild(root.window, "quitDialog");
            inspectSome(3);
            root.window.close();
            tryVerify(() => dialog.opened);

            click("quitButton");
            tryVerify(() => !dialog.visible);
            verify(root.window.visible);

            setup.Continue();
            waitFor(() => !root.window.visible);
            compare(root.window.inspector.progressText, "4 / 17");
        }

        function test_shouldCancelAReferenceWithoutAskingBeforeItCloses() {
            const normalFolder = getAddress("/images/너트 #1/good");
            setup.AddNuts(normalFolder, 20);
            start(root.folder, "금속 너트");
            const dialog = findChild(root.window, "referenceDialog");
            click("createButton");
            tryVerify(() => dialog.opened);
            findChild(dialog, "nameField").text = "새 검사 기준";
            dialog.selectFolder(normalFolder);
            setup.HoldAfterReads(10);
            // The window behind has a button with this name too.
            waitForPolish(root.window);
            mouseClick(setup.FindItems(dialog, "createButton")[0]);
            waitFor(() => setup.IsWaiting());

            root.window.close();
            verify(root.window.visible);
            verify(root.window.reference.creating);
            verify(!findChild(root.window, "quitDialog").visible);

            setup.Continue();
            waitFor(() => !root.window.visible);
            verify(!root.window.reference.creating);
            compare(root.window.reference.name, "금속 너트");
        }
    }
}
