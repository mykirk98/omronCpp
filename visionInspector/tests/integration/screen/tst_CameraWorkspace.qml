import QtQuick
import QtQuick.Controls.Basic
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

    Component {
        id: statusLine

        CameraStatusLine {}
    }

    SignalSpy {
        id: findSpy

        signalName: "clicked"
    }

    WindowTestCase {
        id: testCase

        name: "CameraWorkspace"
        when: windowShown
        window: root.window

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
            resize(1280, 800);
        }

        function resize(width, height) {
            root.window.width = width;
            root.window.height = height;
            // The parts of the window hear of it later.
            tryVerify(() => root.window.contentItem.width === width && root.window.contentItem.height === height);
        }

        function getTexts(name) {
            return setup.GetTexts(find(name));
        }

        function findCell(serial) {
            return findAll("videoCell").find(cell => cell.serial === serial);
        }

        function findLine(serial) {
            return findAll("cameraLine").find(line => line.serial === serial);
        }

        function findTile(number) {
            return findAll("setTile").find(tile => tile.numberText === number);
        }

        // Press the middle of a cell twice. It is a finger, because a simulated mouse leaves too much time between two presses.
        function enlarge(serial) {
            const cell = findCell(serial);
            for (let count = 0; count < 2; ++count)
                touchEvent(cell).press(0, cell).commit().release(0, cell).commit();
            compare(findAll("videoCell"), [cell]);
        }

        // Turn the wheel over the column on the right, as a person does, when a button in it is not in sight.
        function scrollTo(name) {
            const button = find(name);
            if (isInSight(button))
                return;

            const side = find("side");
            mouseWheel(side, 100, 100, 0, button.mapToItem(side, 0, 0).y < 0 ? 1200 : -1200);
            tryVerify(() => !side.moving);
        }

        // The pictures are for a person to look at, next to docs/camera/mockup.html.
        function save(name) {
            waitForPolish(root.window);
            waitFor(() => !isLoading(root.window.contentItem));
            grabImage(root.window.contentItem).save(`${setup.screenshotFolder}/window-${name}.png`);
        }

        function test_shouldLookLikeTheMockup_data() {
            return [
                {
                    "tag": "camera-none",
                    "tools": ["다시 찾기", "연결", "0대", "네트워크", "쓰는 포트 없음", "동시 촬영"],
                    "notices": [["오류", "카메라를 찾지 못했습니다. 카메라의 전원과 케이블을 확인해 주세요. macOS의 시스템 설정 > 개인정보 보호 및 보안 > 로컬 네트워크에서 이 프로그램이 허용되어 있는지도 확인해 주세요.", "다시 찾기"]],
                    "cards": [],
                    "status": ["카메라를 찾지 못함", "묶음 0개"]
                },
                {
                    "tag": "camera-found",
                    "tools": ["다시 찾기", "연결", "0대", "네트워크", "쓰는 포트 없음", "동시 촬영"],
                    "notices": [],
                    "cards": [],
                    "status": ["카메라 9대를 찾음 · 연결한 카메라 없음", "묶음 0개"]
                },
                {
                    "tag": "camera-grid",
                    "tools": ["다시 찾기", "연결", "4대", "네트워크", "포트 1 · 488 / 1000 Mbps", "동시 촬영 (4대)"],
                    "notices": [],
                    "cards": [["1MP_1", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]],
                    "status": ["카메라 4대의 영상을 보는 중", "묶음 0개"]
                },
                {
                    "tag": "camera-single",
                    "tools": ["다시 찾기", "연결", "4대", "네트워크", "포트 1 · 488 / 1000 Mbps", "동시 촬영 (4대)"],
                    "notices": [],
                    "cards": [["12MP_1", "MODEL-12C · 포트 1 · 4096×3000 · 컬러"]],
                    "status": ["카메라 4대의 영상을 보는 중", "묶음 0개"]
                },
                {
                    "tag": "camera-sync",
                    "tools": ["다시 찾기", "연결", "4대", "네트워크", "포트 1 · 488 / 1000 Mbps", "동시 촬영 (4대)"],
                    "notices": [],
                    "cards": [["1MP_1", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]],
                    "status": ["카메라 4대의 영상을 보는 중 · 이미지 저장: /captures/2026-12-29_14-03-11", "묶음 3개"]
                },
                {
                    "tag": "camera-lost",
                    "tools": ["다시 찾기", "연결", "3대", "네트워크", "포트 1 · 368 / 1000 Mbps", "동시 촬영 (3대)"],
                    "notices": [["오류", "카메라 5MP_10의 연결이 끊겼습니다. 케이블을 확인해 주세요. 다시 연결되면 영상이 이어집니다.", "닫기"]],
                    "cards": [["1MP_1", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]],
                    "status": ["카메라 3대의 영상을 보는 중", "묶음 0개"]
                },
                {
                    "tag": "camera-dropped",
                    "tools": ["다시 찾기", "연결", "4대", "네트워크", "포트 1 · 1176 / 1000 Mbps", "동시 촬영 (4대)"],
                    "notices": [["알림", "카메라 12MP_1의 이미지 37장을 받지 못했습니다. 초당 장수를 낮춰 주세요.", "초당 장수 반으로 낮추기"]],
                    "cards": [["12MP_1", "MODEL-12C · 포트 1 · 4096×3000 · 컬러"]],
                    "status": ["카메라 4대의 영상을 보는 중", "묶음 0개"]
                },
                {
                    "tag": "camera-inspecting",
                    "tools": ["다시 찾기", "연결", "3대", "네트워크", "포트 1 · 339 / 1000 Mbps", "동시 촬영 (3대)"],
                    "notices": [],
                    "cards": [["1MP_1", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]],
                    "status": ["카메라 3대의 영상을 보는 중", "묶음 0개"]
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
            compare(getTexts("cameraStatus"), data.status);
            compare(findAll("cameraCard").map(card => setup.GetTexts(card)), data.cards);
            // The rest is the same as in the files of its parts.
            compare(findAll("cameraLine").length, data.tag === "camera-none" ? 0 : 9);
            save(data.tag);
        }

        function test_shouldCaptureASet() {
            start("camera-found");
            const button = find("captureButton");
            verify(!button.enabled);
            verify(button.opacity < 1);

            setup.cameraWorkspace.Connect(["SERIAL1", "SERIAL3", "SERIAL5", "SERIAL6"]);
            compare(button.text, "동시 촬영 (4대)");
            compare(button.opacity, 1);
            click("captureButton");

            waitFor(() => button.enabled && findAll("setTile").length === 1);
            compare(setup.GetTexts(find("setTile")), ["001", "0.34ms"]);
            compare(getTexts("cameraStatus"), ["카메라 4대의 영상을 보는 중 · 이미지 저장: /captures/2026-12-29_14-03-11", "묶음 1개"]);
        }

        function test_shouldKeepTheFiguresDuringACapture() {
            const controls = ["captureButton", "exposureSlider", "gainSlider", "frameRateSlider", "presetBox", "loadButton", "nameButton"];
            const getEnabled = () => controls.filter(name => find(name).enabled);
            const getPort = () => getTexts("cameraToolBar")[4];
            const getRates = () => findAll("rateTag").map(tag => tag.text);
            start("camera-grid");
            compare(getEnabled(), controls);

            setup.HoldSet();
            click("captureButton");
            waitFor(() => setup.IsWaiting() && shows("묶음 001 찍는 중"));
            compare(getTexts("cameraStatus"), ["묶음 001 찍는 중", "묶음 0개"]);
            compare(getEnabled(), []);
            const port = getPort();
            const rates = getRates();
            verify(/^포트 1 · \d+ \/ 1000 Mbps$/.test(port), port);
            compare(rates.length, 4);

            // No image arrives now. The program looks every 250 ms at the images of the last 2 seconds. Those of the first second from now on are there already, because `setup` sends them early, so the figures could only fall after that.
            wait(1500);
            compare(getPort(), port);
            compare(getRates(), rates);
            save("capturing");

            setup.Continue();
            waitFor(() => findTile("001") !== undefined && find("captureButton").enabled);
            compare(getEnabled(), controls);
        }

        function test_shouldShowASetInPlaceOfTheVideos() {
            const getCaptions = () => findAll("captionTag").map(tag => tag.text);
            start("camera-sync");
            compare(findAll("videoCell"), []);
            compare(getCaptions(), Array(4).fill("묶음 003 · 14:03:26.412"));

            click("liveButton");
            compare(getCaptions(), []);
            enlarge("SERIAL3");
            const cell = findCell("SERIAL3");
            mouseClick(findTile("001"));
            compare(findAll("videoCell"), []);
            compare(getCaptions(), Array(4).fill("묶음 001 · 14:03:12.412"));

            // The camera is still the only one.
            click("liveButton");
            compare(findAll("videoCell"), [cell]);
            compare(getCaptions(), []);

            mouseClick(findTile("002"));
            click("captureButton");
            waitFor(() => findTile("004") !== undefined && find("captureButton").enabled);
            compare(findAll("videoCell"), [cell]);
            compare(getCaptions(), []);
        }

        function test_shouldNotTypeIntoTheVideosBehindASet() {
            start("camera-grid");
            setup.cameraWorkspace.AddSet("good");
            enlarge("SERIAL3");
            typeInWindow();
            find("gridButton").forceActiveFocus(Qt.TabFocusReason);

            mouseClick(findTile("001"));
            keyClick(Qt.Key_Space);

            click("liveButton");
            compare(findAll("videoCell"), [findCell("SERIAL3")]);
        }

        // The images are on the disk, whatever became of the cameras.
        function test_shouldShowASetWithoutAnyCamera() {
            start("camera-none");
            setup.cameraWorkspace.AddSet("good");
            compare(findAll("noCamera").length, 1);

            mouseClick(findTile("001"));
            compare(findAll("noCamera"), []);
            compare(findAll("setCell").length, 4);
            save("set-without-cameras");

            click("liveButton");
            compare(findAll("noCamera").length, 1);
            compare(findAll("setCell"), []);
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

        function test_shouldKeepTheSetsWhileTheOtherWorkspaceIsShown() {
            const isTileInSight = number => {
                const left = findTile(number)?.mapToItem(null, 0, 0).x ?? -1;
                return left >= 0 && left + findTile(number).width <= 1280;
            };
            start("camera-grid");
            // More than the window is wide.
            setup.cameraWorkspace.AddSets(20);
            tryVerify(() => isTileInSight("020"));
            mouseClick(findTile("020"));
            const cells = findAll("setCell");
            compare(cells.length, 4);

            click("inspectWorkspaceButton");
            compare(findAll("setTile"), []);
            compare(findAll("setCell"), []);
            click("cameraWorkspaceButton");
            compare(findAll("setCell"), cells);
            compare(getTexts("cameraStatus")[1], "묶음 20개");
            verify(isTileInSight("020"));

            // A capture can end while nobody sees its list.
            mouseWheel(findTile("020"), 40, 30, 100000, 0);
            tryVerify(() => isTileInSight("001"));
            click("inspectWorkspaceButton");
            setup.cameraWorkspace.AddSet("good");
            click("cameraWorkspaceButton");
            tryVerify(() => isTileInSight("021"));
            compare(findAll("videoCell").length, 4);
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
            compare(getTexts("cameraStatus"), ["카메라를 찾는 중", "묶음 0개"]);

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
            compare(getTexts("cameraToolBar"), ["다시 찾기", "연결", "5대", "네트워크", "포트 1 · 488 / 1000 Mbps", "포트 2 · 98 / 1000 Mbps", "동시 촬영 (5대)"]);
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

        function test_shouldCutOffThePortsThatDoNotFit() {
            start("camera-grid");
            setup.cameraWorkspace.Connect(["SERIAL7"]);
            // As if there were more ports.
            root.window.minimumWidth = 0;
            resize(760, 800);

            checkButtons(["findButton", "captureButton"]);
            const button = find("captureButton");
            const place = button.mapToItem(null, 0, 0);
            compare(place.x + button.width, 760 - 12);
            const shot = grabImage(root.window.contentItem);
            for (let x = place.x - 10; x < place.x; ++x) {
                for (let y = place.y; y < place.y + button.height; ++y)
                    verify(Qt.colorEqual(shot.pixel(x, y), Theme.chrome), `nothing before the button at ${x}, ${y}`);
            }
            save("narrow");
        }

        function test_shouldShortenTheStatusBesideTheNumberOfSets() {
            start("camera-sync");
            const line = createTemporaryObject(statusLine, root, {
                "cameraDesk": root.window.cameraDesk,
                "width": 300
            });
            const status = findChild(line, "status");
            const setCount = findChild(line, "setCount");

            verify(status.truncated);
            verify(status.x + status.width + 12 <= setCount.x);
            compare(setCount.x + setCount.width, 300 - 12);
            compare(setCount.width, setCount.implicitWidth);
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

        function test_shouldScrollTheSettingsOnlyWhenTheyAreTooHigh() {
            start("camera-dropped");
            // A color camera with settings that cannot be changed has the highest boxes, and the notice leaves them less room.
            setup.cameraWorkspace.PullCable("SERIAL6");
            const side = find("side");
            const bar = side.ScrollBar.vertical;
            verify(!bar.visible);

            resize(1280, root.window.minimumHeight);
            tryVerify(() => bar.visible);
            const handle = bar.contentItem.mapToItem(side, 0, 0);
            const card = find("cameraCard").mapToItem(side, 0, 0);
            verify(handle.x >= card.x + find("cameraCard").width, "The bar covers nothing");
            verify(handle.x + bar.contentItem.width <= side.width);
            verify(!isInSight(find("nameButton")));
            mouseWheel(side, 100, 100, 0, -1200);
            tryVerify(() => side.atYEnd && !side.moving);
            verify(isInSight(find("nameButton")));

            click("noticeButton");
            tryVerify(() => !bar.visible);
            compare(side.contentY, 0);
        }

        function test_shouldNotMixUpScrollingWithASlider() {
            start("camera-dropped");
            resize(1280, root.window.minimumHeight);
            const side = find("side");
            verify(side.contentHeight > side.height);
            const slider = find("gainSlider");
            const value = slider.value;

            mouseWheel(slider, slider.width / 2, 10, 0, -1200);
            tryVerify(() => side.atYEnd && !side.moving);
            compare(slider.value, value);

            // A hand that moves a slider also goes up or down a little.
            const end = side.contentY;
            mousePress(slider, 20, 10);
            for (let step = 1; step <= 10; ++step)
                mouseMove(slider, 20 + 10 * step, 10 + 3 * step);
            compare(side.contentY, end);
            verify(slider.value > value);
            mouseRelease(slider, 120, 40);
            compare(side.contentY, end);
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
            const names = ["cameraWorkspaceButton", "inspectWorkspaceButton", "findButton", "captureButton", "noticeButton"];
            const sideNames = ["exposureSlider", "gainSlider", "balanceButton", "frameRateSlider", "presetBox", "loadButton", "nameButton"];
            const checkAllButtons = () => {
                checkButtons(names);
                for (const name of sideNames) {
                    scrollTo(name);
                    checkButtons([name]);
                }
            };
            start("camera-dropped");
            resize(1280, data.height);
            setup.cameraWorkspace.Connect(["SERIAL7"]);
            checkAllButtons();
            enlarge("SERIAL7");
            checkButtons(["gridButton"]);

            // Settings that cannot be changed take the most room, because they tell why.
            setup.cameraWorkspace.PullCable("SERIAL7");
            verify(shows("다시 연결되면 이 값을 다시 보냅니다."));
            checkAllButtons();
            save(`full-${data.tag}`);
        }
    }
}
