import QtQuick
import QtTest
import VisionInspector

// The camera workspace in the window, with the program behind it as a person starts it. Only its cameras and its files are made up.
Item {
    id: root

    property Main window: null

    height: 100
    width: 100

    Component {
        id: mainWindow

        Main {}
    }

    Component {
        id: portMeter

        CameraToolBar.PortMeter {}
    }

    SignalSpy {
        id: findSpy

        signalName: "clicked"
    }

    TestCase {
        id: testCase

        name: "CameraWorkspace"
        when: windowShown

        function init() {
            // What QML complains about, and not what Qt says about the fonts of this computer.
            failOnWarning(/\.qml:/);
        }

        function cleanup() {
            // No job must wait while the next program starts.
            setup.Continue();
            testCase.parent = root;
            root.window = null;
        }

        // Start the program in a state of the mockup.
        function start(state) {
            root.window = createTemporaryObject(mainWindow, null, setup.StartCameraProgram(state));
            root.window.width = 1280;
            root.window.height = 800;
        }

        // Wait for something that a job of the program does. A busy computer may take long for it.
        function waitFor(condition) {
            tryVerify(condition, 30000);
        }

        function findAll(name) {
            // The items only move to their places when the next picture is drawn.
            waitForPolish(root.window);
            return setup.FindItems(root.window.contentItem, name);
        }

        function find(name) {
            const items = findAll(name);
            compare(items.length, 1, name);
            return items[0];
        }

        function click(name) {
            mouseClick(find(name));
        }

        function getTexts(name) {
            return setup.GetTexts(find(name));
        }

        function shows(text) {
            return setup.GetTexts(root.window.contentItem).includes(text);
        }

        function findCell(serial) {
            return findAll("videoCell").find(cell => cell.serial === serial);
        }

        function findLine(serial) {
            return findAll("cameraLine").find(line => line.serial === serial);
        }

        // Press the middle of a cell twice. It is a finger, because a simulated mouse leaves too much time between two presses.
        function enlarge(serial) {
            const cell = findCell(serial);
            for (let count = 0; count < 2; ++count)
                touchEvent(cell).press(0, cell).commit().release(0, cell).commit();
            compare(findAll("videoCell"), [cell]);
        }

        // Let the program get the keys, which go to the window that has the test in it.
        function typeInWindow() {
            testCase.parent = root.window.contentItem;
            root.window.requestActivate();
            tryVerify(() => root.window.active);
        }

        // The pictures are for a person to look at, next to docs/camera/mockup.html.
        function save(name) {
            waitForPolish(root.window);
            waitFor(() => !isLoading(root.window.contentItem));
            grabImage(root.window.contentItem).save(`${setup.screenshotFolder}/window-${name}.png`);
        }

        function isLoading(item) {
            return item.status === Image.Loading || Array.from(item.children).some(isLoading);
        }

        function test_shouldLookLikeTheMockup_data() {
            return [
                {
                    "tag": "camera-none",
                    "tools": ["다시 찾기", "연결", "0대", "네트워크", "쓰는 포트 없음"],
                    "notices": [["오류", "카메라를 찾지 못했습니다. 카메라의 전원과 케이블을 확인해 주세요. macOS의 시스템 설정 > 개인정보 보호 및 보안 > 로컬 네트워크에서 이 프로그램이 허용되어 있는지도 확인해 주세요.", "다시 찾기"]],
                    "cards": [],
                    "status": "카메라를 찾지 못함"
                },
                {
                    "tag": "camera-found",
                    "tools": ["다시 찾기", "연결", "0대", "네트워크", "쓰는 포트 없음"],
                    "notices": [],
                    "cards": [],
                    "status": "카메라 9대를 찾음 · 연결한 카메라 없음"
                },
                {
                    "tag": "camera-grid",
                    "tools": ["다시 찾기", "연결", "4대", "네트워크", "포트 1 · 488 / 1000 Mbps"],
                    "notices": [],
                    "cards": [["1MP_1", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]],
                    "status": "카메라 4대의 영상을 보는 중"
                },
                {
                    "tag": "camera-single",
                    "tools": ["다시 찾기", "연결", "4대", "네트워크", "포트 1 · 488 / 1000 Mbps"],
                    "notices": [],
                    "cards": [["12MP_1", "MODEL-12C · 포트 1 · 4096×3000 · 컬러"]],
                    "status": "카메라 4대의 영상을 보는 중"
                },
                {
                    "tag": "camera-lost",
                    "tools": ["다시 찾기", "연결", "3대", "네트워크", "포트 1 · 368 / 1000 Mbps"],
                    "notices": [["오류", "카메라 5MP_10의 연결이 끊겼습니다. 케이블을 확인해 주세요. 다시 연결되면 영상이 이어집니다.", "닫기"]],
                    "cards": [["1MP_1", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]],
                    "status": "카메라 3대의 영상을 보는 중"
                },
                {
                    "tag": "camera-dropped",
                    "tools": ["다시 찾기", "연결", "4대", "네트워크", "포트 1 · 1176 / 1000 Mbps"],
                    "notices": [["알림", "카메라 12MP_1의 이미지 37장을 받지 못했습니다. 초당 장수를 낮춰 주세요.", "초당 장수 반으로 낮추기"]],
                    "cards": [["12MP_1", "MODEL-12C · 포트 1 · 4096×3000 · 컬러"]],
                    "status": "카메라 4대의 영상을 보는 중"
                },
                {
                    "tag": "camera-inspecting",
                    "tools": ["다시 찾기", "연결", "3대", "네트워크", "포트 1 · 339 / 1000 Mbps"],
                    "notices": [],
                    "cards": [["1MP_1", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]],
                    "status": "카메라 3대의 영상을 보는 중"
                }
            ];
        }

        function test_shouldLookLikeTheMockup(data) {
            start(data.tag);
            if (data.tag === "camera-single")
                enlarge("SERIAL6");

            // On a busy computer, fewer images may have arrived while the window was made.
            waitFor(() => shows(data.tools[4]));
            compare(getTexts("cameraToolBar"), data.tools);
            compare(findAll("noticeBar").map(bar => setup.GetTexts(bar)), data.notices);
            compare(getTexts("cameraStatus"), [data.status]);
            compare(findAll("cameraCard").map(card => setup.GetTexts(card)), data.cards);
            // The rest is the same as in the files of its parts.
            compare(findAll("cameraLine").length, data.tag === "camera-none" ? 0 : 9);
            save(data.tag);
        }

        function test_shouldShowOnlyTheWorkspaceThatAPersonChose() {
            start("camera-inspecting");
            enlarge("SERIAL3");
            const cell = findCell("SERIAL3");

            click("inspectWorkspaceButton");
            compare(findAll("cameraWorkspace"), []);
            compare(getTexts("topBar").slice(0, 3), ["모드", "데이터셋", "실시간 캡처"]);
            verify(shows("찍은 이미지 4장"));
            save("inspect");
            mouseClick(findAll("tile").find(tile => tile.index === 1));

            click("cameraWorkspaceButton");
            compare(findAll("cameraWorkspace").length, 1);
            compare(findAll("topBar"), []);
            compare(findAll("tile"), []);
            // The same as before, and not only one that looks like it.
            compare(findAll("videoCell"), [cell]);
            compare(root.window.cameraDesk.selectedSerial, "SERIAL3");
            compare(findAll("cameraLine").length, 9);
            verify(!root.window.cameras.searching);
            verify(root.window.inspector.inspecting);

            click("inspectWorkspaceButton");
            compare(root.window.selection.index, 1);
        }

        function test_shouldNotTypeIntoTheWorkspaceThatIsHidden() {
            start("camera-found");
            // A search would be over before anyone could see it.
            setup.HoldSearch();
            typeInWindow();
            find("findButton").forceActiveFocus(Qt.TabFocusReason);

            click("inspectWorkspaceButton");
            keyClick(Qt.Key_Space);
            verify(!root.window.cameras.searching);

            // The keys are for the same button again when it is there again.
            click("cameraWorkspaceButton");
            keyClick(Qt.Key_Space);
            verify(root.window.cameras.searching);
        }

        function test_shouldKeepTheNoticesOfTheWorkspacesApart() {
            const lost = "카메라 5MP_10의 연결이 끊겼습니다. 케이블을 확인해 주세요. 다시 연결되면 영상이 이어집니다.";
            const noImage = "카메라에서 이미지가 오지 않았습니다. 5초 동안 기다린 뒤 검사를 멈췄습니다. 그때까지 찍은 이미지 5장은 남아 있습니다.";
            const getNotices = () => findAll("message").map(message => message.text);
            const countDots = name => setup.FindItems(find(name), "noticeDot").length;
            start("camera-inspecting");
            compare(findAll("noticeDot"), []);

            setup.Continue();
            waitFor(() => countDots("inspectWorkspaceButton") === 1);
            compare(getNotices(), []);

            setup.cameraWorkspace.PullCable("SERIAL5");
            compare(getNotices(), [lost]);
            compare(countDots("inspectWorkspaceButton"), 1);
            compare(countDots("cameraWorkspaceButton"), 0);

            click("inspectWorkspaceButton");
            compare(getNotices(), [noImage]);
            compare(countDots("inspectWorkspaceButton"), 0);
            compare(countDots("cameraWorkspaceButton"), 1);
            save("two-notices");

            click("cameraWorkspaceButton");
            click("noticeButton");
            compare(getNotices(), []);
            click("inspectWorkspaceButton");
            compare(getNotices(), [noImage]);
            compare(findAll("noticeDot"), []);
        }

        function test_shouldSearchAgainWhenNoCameraWasFound_data() {
            return [
                {
                    "tag": "tool bar",
                    "button": "findButton"
                },
                {
                    "tag": "middle",
                    "button": "findAgainButton"
                },
                {
                    "tag": "notice",
                    "button": "noticeButton"
                }
            ];
        }

        function test_shouldSearchAgainWhenNoCameraWasFound(data) {
            start("camera-none");
            compare(getTexts("noCamera"), ["카메라를 찾지 못했습니다", "케이블과 전원을 확인한 뒤 다시 찾아 주세요.\n검사 작업 공간의 데이터셋 모드는 그대로 쓸 수 있습니다.", "다시 찾기"]);
            verify(!shows("연결한 카메라가 없습니다"));
            verify(find("findButton").enabled);

            setup.HoldSearch();
            click(data.button);
            waitFor(() => setup.IsWaiting());
            compare(findAll("noCamera"), []);
            verify(shows("연결한 카메라가 없습니다"));
            verify(!find("findButton").enabled);
            compare(getTexts("cameraStatus"), ["카메라를 찾는 중"]);

            setup.Continue();
            waitFor(() => findAll("noCamera").length === 1);
            verify(find("findButton").enabled);
        }

        // The keys stay with a button that is hidden when its search begins.
        function test_shouldNotTypeIntoTheButtonThatASearchHides() {
            start("camera-none");
            typeInWindow();
            setup.HoldSearch();
            findSpy.target = find("findAgainButton");
            findSpy.target.forceActiveFocus(Qt.TabFocusReason);
            keyClick(Qt.Key_Space);
            waitFor(() => setup.IsWaiting());
            compare(findAll("noCamera"), []);

            keyClick(Qt.Key_Space);
            compare(findSpy.count, 1);
        }

        function test_shouldTellHowMuchEachPortCarries() {
            const getLoads = () => findAll("load").map(load => [Math.round(100 * load.width / load.parent.width), load.color.toString()]);
            start("camera-grid");
            setup.cameraWorkspace.Connect(["SERIAL7"]);
            compare(getTexts("cameraToolBar"), ["다시 찾기", "연결", "5대", "네트워크", "포트 1 · 488 / 1000 Mbps", "포트 2 · 98 / 1000 Mbps"]);
            compare(getLoads(), [[49, "#2563eb"], [10, "#2563eb"]]);

            setup.cameraWorkspace.SetFrameRate("SERIAL6", 5);
            compare(getLoads(), [[88, "#d98a00"], [10, "#2563eb"]]);
            save("two-ports");
        }

        function test_shouldShowNoBarForAPortOfUnknownSpeed() {
            const meter = createTemporaryObject(portMeter, root, {
                "modelData": {
                    "text": "포트 1 · 373 Mbps",
                    "share": 0,
                    "high": false,
                    "limited": false
                }
            });

            compare(setup.GetTexts(meter), ["포트 1 · 373 Mbps"]);
            compare(setup.FindItems(meter, "loadBar"), []);
        }

        function test_shouldNameTheCameraOfTheSettings() {
            const getCards = () => findAll("cameraCard").map(card => setup.GetTexts(card));
            const pressLine = line => mouseClick(line, line.width / 2, line.height - 10);
            start("camera-grid");

            pressLine(findLine("SERIAL5"));
            compare(getCards(), [["5MP_10", findLine("SERIAL5").detailText]]);
            mouseClick(findCell("SERIAL6"));
            compare(getCards(), [["12MP_1", findLine("SERIAL6").detailText]]);

            // There are no settings of a camera that is not connected.
            pressLine(findLine("SERIAL2"));
            compare(getCards(), []);
            verify(shows("카메라를 연결하고 고르면 설정이 여기에 나옵니다."));
        }

        function test_shouldNotChangeTheWorkspaceBehindTheWindowForSaving() {
            const buttons = ["cameraWorkspaceButton", "inspectWorkspaceButton"];
            start("camera-grid");
            const dialog = findChild(root.window, "presetDialog");
            verify(buttons.every(name => find(name).enabled));

            click("nameButton");
            tryVerify(() => dialog.opened);
            verify(!buttons.some(name => find(name).enabled));
            save("preset-dialog");

            click("cancelButton");
            tryVerify(() => !dialog.visible);
            verify(buttons.every(name => find(name).enabled));
        }

        function test_shouldCloseAtOnceWithConnectedCameras() {
            start("camera-grid");

            root.window.close();

            verify(!root.window.visible);
        }

        function test_shouldAskBeforeItStopsAnInspection() {
            start("camera-inspecting");
            const dialog = findChild(root.window, "quitDialog");

            root.window.close();
            tryVerify(() => dialog.opened);
            verify(shows("검사를 멈추고 끌까요?"));
            verify(root.window.workspace.camera);
            save("quit-question");
            click("keepButton");
            tryVerify(() => !dialog.visible);
            verify(root.window.inspector.inspecting);

            root.window.close();
            tryVerify(() => dialog.opened);
            click("quitButton");
            setup.Continue();
            waitFor(() => !root.window.visible);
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
            const names = ["cameraWorkspaceButton", "inspectWorkspaceButton", "findButton", "noticeButton", "exposureSlider", "gainSlider", "balanceButton", "frameRateSlider", "presetBox", "loadButton", "nameButton"];
            start("camera-dropped");
            root.window.height = data.height;
            setup.cameraWorkspace.Connect(["SERIAL7"]);
            checkButtons(names);
            enlarge("SERIAL7");
            checkButtons(["gridButton"]);

            // Settings that cannot be changed take the most room, because they tell why.
            setup.cameraWorkspace.PullCable("SERIAL7");
            verify(shows("다시 연결되면 이 값을 다시 보냅니다."));
            checkButtons(names);
            save(`full-${data.tag}`);
        }
    }
}
