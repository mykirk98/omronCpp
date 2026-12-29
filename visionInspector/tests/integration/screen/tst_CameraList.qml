import QtQuick
import QtTest
import VisionInspector

// The list at the left of the camera workspace, with the program behind it. It is as high as in a window of 1280 x 800.
Item {
    id: main

    height: 722
    width: 400

    Component {
        id: cameraList

        CameraList {
            height: main.height
        }
    }

    TestCase {
        // The list on the screen, and what the program gives to its window.
        property CameraList list: null
        property var program: null

        name: "CameraList"
        when: windowShown

        function cleanup() {
            // No job must wait while the next program starts.
            setup.Continue();
            list = null;
            program = null;
        }

        function start(state) {
            program = setup.StartCameraProgram(state);
            list = createTemporaryObject(cameraList, main, {
                "cameraDesk": program.cameraDesk
            });
            settle();
        }

        // Wait for something that a job of the program does. A busy computer may take long for it.
        function waitFor(condition) {
            tryVerify(condition, 30000);
        }

        // The items only move to their places when the next picture is drawn.
        function settle() {
            waitForPolish(main.Window.window);
        }

        function getLines() {
            return setup.FindItems(list, "cameraLine");
        }

        function findLine(serial) {
            return getLines().find(line => line.serial === serial);
        }

        function findCheck(serial) {
            return findChild(findLine(serial), "check");
        }

        function getStatus(serial) {
            return findLine(serial).statusKind;
        }

        // List the cameras whose box shows a check.
        function getChecked() {
            return getLines().filter(line => findChild(line, "check").checked).map(line => line.serial);
        }

        // List the cameras whose check can be changed.
        function getCheckable() {
            return getLines().filter(line => findChild(line, "check").enabled).map(line => line.serial);
        }

        function pressCheck(serial) {
            settle();
            mouseClick(findCheck(serial));
        }

        // Press a line where nothing but its text is.
        function pressLine(serial) {
            settle();
            const line = findLine(serial);
            mouseClick(line, line.width / 2, line.height - 10);
        }

        // Begin a search, which then waits until `setup.Continue` is called.
        function beginSearch() {
            setup.HoldSearch();
            program.cameras.Find();
            waitFor(() => setup.IsWaiting());
            verify(program.cameras.searching);
        }

        // The pictures are for a person to look at.
        function save(name) {
            settle();
            grabImage(list).save(`${setup.screenshotFolder}/camera-list-${name}.png`);
        }

        function test_shouldTellWhichCamerasWereFound() {
            start("camera-found");

            compare(setup.GetTexts(list)[0], "카메라 9대");
            compare(getLines().map(line => setup.GetTexts(line)), [["1MP_1", "찾음", "MODEL-1M · 포트 1"], ["1MP_2", "찾음", "MODEL-1M · 포트 1"], ["5MP_1", "찾음", "MODEL-5C · 포트 1"], ["5MP_2", "찾음", "MODEL-5C · 포트 1"], ["5MP_10", "찾음", "MODEL-5M · 포트 1"], ["12MP_1", "찾음", "MODEL-12C · 포트 1"], ["12MP_2", "찾음", "MODEL-12C · 포트 2"], ["MODEL-1M (SERIAL8)", "찾음", "MODEL-1M · 포트 2"], ["MODEL-1M (SERIAL9)", "사용 중", "MODEL-1M · 포트 2"]]);
            compare(getChecked(), []);
            verify(getLines().every(line => !line.selected));
            save("found");
        }

        function test_shouldTellThatNoCameraWasFound() {
            start("camera-none");

            compare(setup.GetTexts(list), ["카메라", "찾은 카메라가 없습니다."]);
            save("none");

            beginSearch();
            compare(setup.GetTexts(list), ["카메라"]);
            setup.Continue();
            waitFor(() => setup.GetTexts(list).includes("찾은 카메라가 없습니다."));
        }

        function test_shouldTellAScreenReaderWhichCameraACheckConnects() {
            start("camera-found");

            compare(findCheck("SERIAL6").Accessible.name, "12MP_1 연결");
        }

        function test_shouldTellWhatTheImagesOfAConnectedCameraAreLike() {
            start("camera-grid");

            compare(setup.GetTexts(findLine("SERIAL1")), ["1MP_1", "연결됨", "MODEL-1M · 포트 1 · 1440×1080 · 흑백"]);
            compare(setup.GetTexts(findLine("SERIAL6")), ["12MP_1", "연결됨", "MODEL-12C · 포트 1 · 4096×3000 · 컬러"]);
            compare(getChecked(), ["SERIAL1", "SERIAL3", "SERIAL5", "SERIAL6"]);
            save("connected");
        }

        // Check that a text is in its line as a whole, and that no other text of the line is in its place.
        function verifyWhole(line, name) {
            const text = findChild(line, name);
            verify(!text.truncated, text.text);
            verify(text.contentWidth <= text.width, `${text.text}: ${text.contentWidth} in ${text.width}`);
            verify(text.contentHeight <= text.height, `${text.text}: ${text.contentHeight} in ${text.height}`);
            verify(text.x + text.width <= line.width && text.y + text.height <= line.height, text.text);
            const status = findChild(line, "status");
            verify(name === "name" ? text.x + text.width < status.x : text.y >= status.y + status.height, text.text);
        }

        function test_shouldShowLongTextsAsAWhole() {
            start("camera-grid");
            const line = findLine("SERIAL6");
            const next = findLine("SERIAL7");
            // The cameras of the tests have shorter names than real ones.
            findChild(line, "name").text = "STC-MCS122BPOE (SERIAL6)";
            findChild(line, "detail").text = "STC-MCS122BPOE · 포트 1 · 4096×3000 · 컬러";
            settle();

            for (const shown of getLines()) {
                verifyWhole(shown, "name");
                verifyWhole(shown, "detail");
            }
            verify(findChild(line, "name").lineCount > 1);
            verify(findChild(line, "detail").lineCount > 1);
            compare(next.y, line.y + line.height);
            save("long-texts");
        }

        function test_shouldConnectACameraThatIsChecked() {
            start("camera-found");
            setup.HoldConnection();

            pressCheck("SERIAL3");
            // The press is not one on the line, which would select the camera.
            compare(program.cameraDesk.selectedSerial, "");
            waitFor(() => getStatus("SERIAL3") === "connecting");
            compare(getFocusRings(), []);
            compare(setup.GetTexts(findLine("SERIAL3"))[1], "연결하는 중");
            compare(getChecked(), ["SERIAL3"]);

            setup.Continue();
            waitFor(() => getStatus("SERIAL3") === "connected");
            compare(getChecked(), ["SERIAL3"]);
            verify(findLine("SERIAL3").selected);
        }

        function test_shouldDisconnectACameraWhoseCheckIsRemoved() {
            start("camera-grid");

            // The box is small, so a press right next to it is one on it too.
            const box = findCheck("SERIAL5").indicator;
            mouseClick(box, -4, box.height / 2);

            waitFor(() => getStatus("SERIAL5") === "found");
            compare(getChecked(), ["SERIAL1", "SERIAL3", "SERIAL6"]);
            verify(findLine("SERIAL1").selected);
        }

        function test_shouldShowNoCheckThatTheProgramDidNotTakeOver() {
            start("camera-found");
            setup.HoldConnection();
            pressCheck("SERIAL3");
            waitFor(() => setup.IsWaiting() && getChecked().includes("SERIAL3"));
            pressCheck("SERIAL3");
            waitFor(() => !getChecked().includes("SERIAL3"));
            // The attempt to connect goes on until the network answers, and the camera cannot be checked again before.
            compare(getStatus("SERIAL3"), "connecting");
            verify(findCheck("SERIAL3").enabled);

            pressCheck("SERIAL3");
            compare(getChecked(), []);

            // The program takes over the checks one after the other.
            pressCheck("SERIAL4");
            waitFor(() => getChecked().includes("SERIAL4"));
            compare(getChecked(), ["SERIAL4"]);
            compare(getStatus("SERIAL3"), "connecting");
        }

        function test_shouldDrawTheCheck() {
            start("camera-grid");
            const shot = grabImage(list);
            const isBlue = serial => {
                const box = findCheck(serial).indicator;
                // Between the border and the mark.
                const place = box.mapToItem(list, 3, 3);
                return shot.blue(place.x, place.y) - shot.red(place.x, place.y) > 100;
            };

            compare(getLines().map(line => line.serial).filter(isBlue), ["SERIAL1", "SERIAL3", "SERIAL5", "SERIAL6"]);
        }

        function test_shouldNotChangeTheCheckOfACameraInUse() {
            start("camera-found");
            compare(getCheckable(), ["SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5", "SERIAL6", "SERIAL7", "SERIAL8"]);

            pressCheck("SERIAL9");

            compare(getChecked(), []);
            compare(program.cameraDesk.selectedSerial, "");
        }

        function test_shouldNotChangeTheCheckOfACameraThatInspects() {
            start("camera-inspecting");
            compare(setup.GetTexts(findLine("SERIAL1"))[1], "검사 중");
            compare(String(findChild(findLine("SERIAL1"), "statusText").color), String(Theme.accent));
            verify(!findCheck("SERIAL1").enabled);
            verify(findCheck("SERIAL3").enabled);
            pressLine("SERIAL3");

            pressCheck("SERIAL1");

            compare(getChecked(), ["SERIAL1", "SERIAL3", "SERIAL5", "SERIAL6"]);
            compare(program.cameraDesk.selectedSerial, "SERIAL3");
            pressLine("SERIAL1");
            save("inspecting");
        }

        function test_shouldChangeNoCheckDuringASearch() {
            start("camera-grid");
            beginSearch();
            compare(getCheckable(), []);

            pressCheck("SERIAL2");
            compare(getChecked(), ["SERIAL1", "SERIAL3", "SERIAL5", "SERIAL6"]);
            compare(program.cameraDesk.selectedSerial, "SERIAL1");
            // The lines can be pressed all the same.
            pressLine("SERIAL5");
            compare(program.cameraDesk.selectedSerial, "SERIAL5");
            save("searching");

            setup.Continue();
            waitFor(() => getCheckable().length === 8);
        }

        function test_shouldSelectThePressedLine_data() {
            return [
                {
                    "tag": "connected",
                    "serial": "SERIAL6"
                },
                {
                    "tag": "found",
                    "serial": "SERIAL2"
                },
                {
                    "tag": "in use",
                    "serial": "SERIAL9"
                }
            ];
        }

        function test_shouldSelectThePressedLine(data) {
            start("camera-grid");
            const isMarked = (shot, line) => {
                const place = line.mapToItem(list, 1, line.height / 2);
                return shot.blue(place.x, place.y) - shot.red(place.x, place.y) > 100;
            };

            pressLine(data.serial);

            compare(program.cameraDesk.selectedSerial, data.serial);
            const shot = grabImage(list);
            compare(getLines().filter(line => isMarked(shot, line)).map(line => line.serial), [data.serial]);
            compare(getChecked(), ["SERIAL1", "SERIAL3", "SERIAL5", "SERIAL6"]);
        }

        function test_shouldShowEveryStatus() {
            start("camera-grid");
            setup.cameraWorkspace.PullCable("SERIAL5");
            setup.HoldConnection();
            pressCheck("SERIAL2");
            waitFor(() => getStatus("SERIAL2") === "connecting");
            pressLine("SERIAL6");

            compare(getLines().map(line => setup.GetTexts(line)[1]), ["연결됨", "연결하는 중", "연결됨", "찾음", "연결 끊김", "연결됨", "찾음", "찾음", "사용 중"]);
            compare(getChecked(), ["SERIAL1", "SERIAL2", "SERIAL3", "SERIAL5", "SERIAL6"]);
            const getColor = serial => String(findChild(findLine(serial), "statusText").color);
            compare(["SERIAL1", "SERIAL5", "SERIAL2", "SERIAL4", "SERIAL9"].map(getColor), [Theme.ok, Theme.ng, Theme.muted, Theme.muted, Theme.muted].map(String));
            save("mixed");
        }

        // Press the tab key until the box of a camera gets the keys, as a person does.
        function tabTo(serial) {
            for (let presses = 0; presses < 9 && !findCheck(serial).activeFocus; ++presses)
                keyClick(Qt.Key_Tab);
            verify(findCheck(serial).activeFocus);
        }

        function getFocusRings() {
            return getLines().filter(line => findChild(line, "focusRing").visible).map(line => line.serial);
        }

        function test_shouldChangeChecksWithTheKeyboard() {
            start("camera-found");
            const reached = [];
            for (let presses = 0; presses < 8; ++presses) {
                keyClick(Qt.Key_Tab);
                reached.push(...getFocusRings());
            }
            compare(reached, ["SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5", "SERIAL6", "SERIAL7", "SERIAL8"]);
            save("focus");

            keyClick(Qt.Key_Space);

            waitFor(() => getStatus("SERIAL8") === "connected");
            compare(getChecked(), ["SERIAL8"]);
            compare(getFocusRings(), ["SERIAL8"]);
        }

        // Tell whether the whole line can be seen in a list that is too low for all of them.
        function isInSight(serial) {
            const lines = findChild(list, "lines");
            const line = findLine(serial);
            return line.y >= lines.contentY && line.y + line.height <= lines.contentY + lines.height;
        }

        function test_shouldScrollToTheLinesThatDoNotFit() {
            start("camera-found");
            list.height = 200;
            settle();
            verify(isInSight("SERIAL1") && !isInSight("SERIAL9"));

            mouseWheel(list, 100, 150, 0, -2000);
            tryVerify(() => isInSight("SERIAL9") && !isInSight("SERIAL1"));

            // The keys bring the line that they are for into sight, in both directions.
            tabTo("SERIAL1");
            verify(isInSight("SERIAL1"));
            tabTo("SERIAL7");
            verify(isInSight("SERIAL7"));
            save("scrolled");
        }

        function test_shouldKeepTheFocusAndThePlaceWhenTheListChanges() {
            start("camera-found");
            list.height = 200;
            tabTo("SERIAL7");
            const lines = findChild(list, "lines");
            const place = lines.contentY;
            verify(place > 0);
            const check = findCheck("SERIAL7");

            beginSearch();
            verify(!check.enabled);
            setup.Continue();
            waitFor(() => check.enabled);
            compare(getFocusRings(), ["SERIAL7"]);

            // Another line changes, below the place that is in sight.
            setup.cameraWorkspace.SetInUse("SERIAL8", true);
            compare(getFocusRings(), ["SERIAL7"]);
            compare(lines.contentY, place);

            keyClick(Qt.Key_Space);
            waitFor(() => getStatus("SERIAL7") === "connected");
            compare(findCheck("SERIAL7"), check);
            compare(getFocusRings(), ["SERIAL7"]);
        }
    }
}
