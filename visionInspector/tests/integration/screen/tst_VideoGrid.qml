import QtQuick
import QtTest
import VisionInspector

// The videos in the middle of the camera workspace, with the program behind them as a person starts it.
Item {
    id: root

    property VideoGrid grid: null

    height: 580
    width: 744

    Component {
        id: gridComponent

        VideoGrid {
            anchors.fill: parent
        }
    }

    Component {
        id: cellComponent

        VideoCell {
            enlarged: false
            frames: null
            height: 192
            liveDotLit: true
            lostText: ""
            name: ""
            overlayKind: ""
            overlayText: ""
            rateText: ""
            selected: false
            serial: "SERIAL1"
            width: 246
        }
    }

    SignalSpy {
        id: enlargedSpy

        signalName: "enlargedChanged"
        target: root.grid
    }

    TestCase {
        id: testCase

        name: "VideoGrid"
        when: windowShown

        function init() {
            failOnWarning(/VideoGrid.qml|VideoCell.qml/);
        }

        function cleanup() {
            root.grid = null;
        }

        // Start the program in a state of the mockup.
        function start(state) {
            root.grid = createTemporaryObject(gridComponent, root, {
                "cameraDesk": setup.StartCameraProgram(state).cameraDesk
            });
        }

        // Find the cells that a person sees, once they are where they belong.
        function getCells() {
            waitForPolish(root.Window.window);
            return setup.FindItems(root.grid, "videoCell");
        }

        function getCell(serial) {
            const cells = getCells().filter(cell => cell.serial === serial);
            compare(cells.length, 1, serial);
            return cells[0];
        }

        function getSerials() {
            return getCells().map(cell => cell.serial);
        }

        // List the cameras whose cells look selected.
        function getFramed() {
            return getCells().filter(cell => setup.FindItems(cell, "selectionFrame").length > 0).map(cell => cell.serial);
        }

        // Find the one visible part of a cell or of the grid with a name.
        function find(part, name) {
            const items = setup.FindItems(part, name);
            compare(items.length, 1, name);
            return items[0];
        }

        function getArea(item) {
            const place = item.mapToItem(root.grid, 0, 0);
            return Qt.rect(place.x, place.y, item.width, item.height);
        }

        // Press one place fast several times, which is the middle of an item at first. It is a finger, because a simulated mouse leaves too much time between two presses.
        function press(item, times) {
            const place = item.mapToItem(root, item.width / 2, item.height / 2);
            for (let count = 0; count < times; ++count)
                touchEvent(root).press(0, root, place.x, place.y).commit().release(0, root, place.x, place.y).commit();
        }

        // List the places without repeats, in the order in which they come first.
        function getDistinct(values) {
            return values.filter((value, index) => values.indexOf(value) === index);
        }

        // Read how bright a cell is on the left above its middle, where the video is and no text.
        function getBrightness(serial) {
            const area = getArea(getCell(serial));
            return grabImage(root.grid).green(Math.round(area.x + area.width * 0.4), Math.round(area.y + area.height * 0.25));
        }

        // Read how bright the brightest pixel of an item is, which is one of its text.
        function getInk(item) {
            const area = getArea(item);
            const shot = grabImage(root.grid);
            let brightest = 0;
            for (let x = area.x; x < area.right; ++x)
                for (let y = area.y; y < area.bottom; ++y)
                    brightest = Math.max(brightest, shot.green(x, y));

            return brightest;
        }

        // The pictures are for a person to look at.
        function save(name) {
            waitForPolish(root.Window.window);
            grabImage(root.grid).save(`${setup.screenshotFolder}/video-grid-${name}.png`);
        }

        function test_shouldTellHowToConnectWithoutACell() {
            start("camera-found");

            compare(getCells().length, 0);
            compare(root.grid.count, 0);
            compare(setup.GetTexts(root.grid), ["연결한 카메라가 없습니다", "왼쪽 목록에서 카메라를 체크하면 연결하고 영상을 보여줍니다."]);
            save("empty");
        }

        function test_shouldArrangeUpToNineCells() {
            start("camera-found");
            setup.cameraWorkspace.SetInUse("SERIAL9", false);
            const serials = ["SERIAL9", "SERIAL3", "SERIAL1", "SERIAL6", "SERIAL2", "SERIAL8", "SERIAL5", "SERIAL4", "SERIAL7"];
            const expected = [[1, 1], [2, 1], [2, 2], [2, 2], [3, 2], [3, 2], [3, 3], [3, 3], [3, 3]];
            let first = null;

            for (let count = 1; count <= serials.length; ++count) {
                setup.cameraWorkspace.Connect([serials[count - 1]]);
                const cells = getCells();
                const areas = cells.map(getArea);
                const left = getDistinct(areas.map(area => area.x));
                const top = getDistinct(areas.map(area => area.y));

                compare(cells.length, count);
                compare([left.length, top.length], expected[count - 1], `${count} cells`);
                // From left to right and then down, in the order of the list.
                compare(getSerials(), serials.slice(0, count).sort());
                areas.forEach((area, index) => {
                    compare(area.x, left[index % left.length]);
                    compare(area.y, top[Math.floor(index / left.length)]);
                    fuzzyCompare(area.width, (root.width - 2 * (left.length - 1)) / left.length, 1);
                    fuzzyCompare(area.height, (root.height - 2 * (top.length - 1)) / top.length, 1);
                });
                // A cell that is made anew would show no video for a moment.
                first = first ?? cells[0];
                compare(getCell(serials[0]), first);
            }

            save("nine");
        }

        function test_shouldShowHowTheImagesArrive() {
            start("camera-dropped");
            const names = {
                "SERIAL1": ["12.0장/초", "1MP_1"],
                "SERIAL3": ["3.0장/초", "5MP_1"],
                "SERIAL5": ["3.0장/초", "5MP_10"],
                "SERIAL6": ["8.0장/초", "받지 못함 37장", "12MP_1"]
            };

            for (const cell of getCells()) {
                compare(setup.GetTexts(cell), names[cell.serial]);
                const nameArea = getArea(find(cell, "nameTag"));
                const rateArea = getArea(find(cell, "rateTag"));
                const area = getArea(cell);
                compare(Qt.point(nameArea.x - area.x, nameArea.y - area.y), Qt.point(8, 8));
                compare(Qt.point(area.right - rateArea.right, rateArea.y - area.y), Qt.point(8, 8));
            }

            compare(setup.FindItems(root.grid, "lostTag").length, 1);
            const large = getArea(getCell("SERIAL6"));
            const lostArea = getArea(find(root.grid, "lostTag"));
            compare(Qt.point(lostArea.x - large.x, large.bottom - lostArea.bottom), Qt.point(8, 8));
            save("dropped");
        }

        function test_shouldSelectTheCameraOfACell() {
            start("camera-grid");
            compare(getFramed(), ["SERIAL1"]);

            mouseClick(getCell("SERIAL5"));

            compare(root.grid.cameraDesk.selectedSerial, "SERIAL5");
            compare(getFramed(), ["SERIAL5"]);
            compare(getCells().length, 4);
            save("four");
        }

        function test_shouldEnlargeTheCellThatIsPressedTwice() {
            start("camera-single");
            const cells = getCells();

            press(getCell("SERIAL5"), 2);

            compare(getSerials(), ["SERIAL5"]);
            compare(getArea(getCell("SERIAL5")), Qt.rect(0, 0, root.width, root.height));
            compare(root.grid.cameraDesk.selectedSerial, "SERIAL5");
            compare(setup.GetTexts(find(root.grid, "enlargedBar")), ["5MP_10만 크게 보는 중", "격자로"]);
            compare(root.grid.count, 4);

            press(getCell("SERIAL5"), 2);

            compare(getCells(), cells);
            compare(setup.FindItems(root.grid, "enlargedBar").length, 0);
        }

        function test_shouldGoBackToAllCellsWithTheButton() {
            start("camera-single");
            press(getCell("SERIAL6"), 2);
            save("enlarged");

            mouseClick(find(root.grid, "gridButton"));

            compare(getCells().length, 4);
            compare(root.grid.cameraDesk.selectedSerial, "SERIAL6");
        }

        // A person selects it in the list.
        function test_shouldEnlargeAnotherCameraThatIsSelected() {
            start("camera-grid");
            press(getCell("SERIAL5"), 2);

            root.grid.cameraDesk.Select("SERIAL3");

            compare(getSerials(), ["SERIAL3"]);
            compare(setup.GetTexts(find(root.grid, "enlargedBar")), ["5MP_1만 크게 보는 중", "격자로"]);
        }

        // The program selects it as soon as it is connected, when its cell is new.
        function test_shouldEnlargeAnotherCameraThatWasConnected() {
            start("camera-grid");
            press(getCell("SERIAL5"), 2);
            enlargedSpy.clear();

            setup.cameraWorkspace.Connect(["SERIAL2"]);

            compare(getSerials(), ["SERIAL2"]);
            compare(enlargedSpy.count, 0);
        }

        function test_shouldGoBackToAllCellsWhenACameraWithoutACellIsSelected() {
            start("camera-grid");
            press(getCell("SERIAL5"), 2);

            root.grid.cameraDesk.Select("SERIAL2");
            compare(getCells().length, 4);
            root.grid.cameraDesk.Select("SERIAL5");

            compare(getCells().length, 4);
        }

        // The program can select a camera that was connected just then.
        function test_shouldEnlargeThePressedCameraWhenAnotherIsSelectedBetweenThePresses() {
            start("camera-grid");
            const cell = getCell("SERIAL5");

            press(cell, 1);
            root.grid.cameraDesk.Select("SERIAL1");
            press(cell, 1);

            compare(getSerials(), ["SERIAL5"]);
        }

        function test_shouldGoBackToAllCellsWithTwoMoreFastPresses() {
            start("camera-grid");

            press(getCell("SERIAL5"), 4);

            compare(getCells().length, 4);
        }

        // The second press goes to the cell below the button, which is gone by then.
        function test_shouldGoBackToAllCellsWhenTheButtonIsPressedTwice() {
            start("camera-grid");
            press(getCell("SERIAL3"), 2);

            mouseDoubleClickSequence(find(root.grid, "gridButton"));

            compare(getCells().length, 4);
        }

        // The button that a person pressed with the keyboard is gone, and the next key must not reach it.
        function test_shouldStayWithAllCellsWhenTheKeyboardGoesOn() {
            start("camera-grid");
            press(getCell("SERIAL3"), 2);
            keyClick(Qt.Key_Tab);
            verify(find(root.grid, "gridButton").activeFocus);

            keyClick(Qt.Key_Space);
            compare(getCells().length, 4);
            keyClick(Qt.Key_Space);

            compare(getCells().length, 4);
        }

        // The other workspace hides this one.
        function test_shouldKeepTheCellEnlargedWhileHidden() {
            start("camera-grid");
            press(getCell("SERIAL3"), 2);

            root.grid.visible = false;
            root.grid.visible = true;

            compare(getSerials(), ["SERIAL3"]);
        }

        function test_shouldGoBackToAllCellsWhenTheEnlargedOneGoes() {
            start("camera-grid");
            press(getCell("SERIAL3"), 2);

            root.grid.cameraDesk.Check("SERIAL3", false);

            tryVerify(() => getCells().length === 3, 30000);
            compare(getSerials(), ["SERIAL1", "SERIAL5", "SERIAL6"]);
            // This one has a cell, but nobody asked to enlarge it.
            compare(root.grid.cameraDesk.selectedSerial, "SERIAL1");

            setup.cameraWorkspace.Connect(["SERIAL3"]);

            compare(getSerials(), ["SERIAL1", "SERIAL3", "SERIAL5", "SERIAL6"]);
        }

        function test_shouldKeepTheEnlargedCellWhenAnotherOneGoes() {
            start("camera-grid");
            press(getCell("SERIAL5"), 2);

            root.grid.cameraDesk.Check("SERIAL1", false);

            tryVerify(() => root.grid.count === 3, 30000);
            compare(getSerials(), ["SERIAL5"]);
        }

        // No image comes after the one that arrives while the cell is hidden, so nothing else can bring it to the screen.
        function test_shouldShowTheLastImageThatCameWhileAnotherCellWasEnlarged() {
            start("camera-grid");
            setup.cameraWorkspace.SendGrey("SERIAL5", 0);
            tryVerify(() => getBrightness("SERIAL5") === 0);
            press(getCell("SERIAL1"), 2);
            compare(getSerials(), ["SERIAL1"]);

            setup.cameraWorkspace.SendGrey("SERIAL5", 200);
            setup.cameraWorkspace.PullCable("SERIAL5");
            mouseClick(find(root.grid, "gridButton"));

            compare(getCells().length, 4);
            // The shade over a video that stopped lets 22 % of it through.
            fuzzyCompare(getBrightness("SERIAL5"), 0.22 * 200 + 0.78 * 14, 2);
        }

        function test_shouldCoverTheLastImageOfALostCamera() {
            start("camera-grid");
            setup.cameraWorkspace.PullCable("SERIAL5");
            const cell = getCell("SERIAL5");
            const lines = setup.FindItems(cell, "overlayLine");

            compare(lines.map(line => line.text), ["연결 끊김", "다시 연결하는 중"]);
            compare(lines.map(line => line.font.bold), [true, false]);
            verify(Qt.colorEqual(lines[0].color, "#ff8b82"));
            verify(Qt.colorEqual(lines[1].color, "#c9d0d9"));
            // The shade does not lie over the name.
            fuzzyCompare(getInk(find(cell, "nameTag")), getInk(find(getCell("SERIAL3"), "nameTag")), 30);
            compare(setup.FindItems(cell, "rateTag").length, 0);
            compare(setup.FindItems(root.grid, "overlayLine").length, 2);
            save("lost");
        }

        function test_shouldTellThatTheInspectionUsesACamera() {
            start("camera-inspecting");
            const cell = getCell("SERIAL1");
            const lines = setup.FindItems(cell, "overlayLine");

            compare(lines.map(line => line.text), ["검사 작업 공간이 쓰는 중", "검사가 멈추면 영상이 다시 나옵니다"]);
            compare(lines.map(line => line.font.bold), [true, false]);
            verify(Qt.colorEqual(lines[0].color, "white"));
            compare(setup.FindItems(cell, "rateTag").length, 0);
            compare(setup.FindItems(root.grid, "overlayLine").length, 2);
            save("inspecting");
        }

        // The cell is as large as one of nine in the smallest window.
        function test_shouldKeepLongTextsInASmallCell() {
            const cell = createTemporaryObject(cellComponent, root, {
                "name": "<b>카메라</b> MODEL-12C (SERIAL123456789)",
                "rateText": "120.0장/초"
            });

            const nameTag = find(cell, "nameTag");
            const rateTag = find(cell, "rateTag");
            verify(setup.GetTexts(cell).includes(cell.name));
            verify(nameTag.truncated);
            verify(nameTag.x + nameTag.width < rateTag.x);
            compare(rateTag.x + rateTag.width, cell.width - 8);
        }
    }
}
