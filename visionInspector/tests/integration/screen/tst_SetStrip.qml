import QtQuick
import QtTest
import VisionInspector

// The list of sets at the bottom of the camera workspace, as wide as in a window of 1280 x 800. The program behind it has no cameras, because the sets come from `setup.cameraWorkspace`.
Item {
    id: main

    height: 106
    width: 1280

    Component {
        id: setStrip

        SetStrip {
            width: main.width
        }
    }

    TestCase {
        property SetListModel sets: null
        property SetStrip strip: null

        name: "SetStrip"
        when: windowShown

        function init() {
            setup.StartCameraProgram("camera-none");
            sets = setup.cameraWorkspace.sets;
            strip = createTemporaryObject(setStrip, main, {
                "sets": sets
            });
        }

        // The items only move to their places when the next picture is drawn.
        function settle() {
            waitForPolish(main.Window.window);
        }

        function getTiles() {
            settle();
            return setup.FindItems(strip, "setTile");
        }

        // Find the tile of a set, or nothing when the strip did not make it.
        function findTile(number) {
            return getTiles().find(tile => tile.numberText === number);
        }

        // Tell whether the whole tile of a set can be seen.
        function isInSight(number) {
            const tile = findTile(number);
            if (tile === undefined)
                return false;
            const left = tile.mapToItem(strip, 0, 0).x;
            return left >= 0 && left + tile.width <= strip.width;
        }

        // List the sets whose tile has a blue frame.
        function getFramed() {
            const shot = grabImage(strip);
            return getTiles().filter(tile => {
                const top = tile.mapToItem(strip, tile.width / 2, 0);
                return shot.blue(top.x, top.y) - shot.red(top.x, top.y) > 100;
            }).map(tile => tile.numberText);
        }

        // The pictures are for a person to look at.
        function save(name) {
            settle();
            grabImage(strip).save(`${setup.screenshotFolder}/set-strip-${name}.png`);
        }

        function test_shouldTellTheNumberAndTheSpreadOfEachSet() {
            for (const kind of ["good", "missing", "unmeasured", "late", "split"])
                setup.cameraWorkspace.AddSet(kind);

            compare(getTiles().map(tile => setup.GetTexts(tile)), [["001", "0.34ms"], ["002", "3대만"], ["003", "—"], ["004", "1.20ms"], ["005", "0.34ms"]]);
            save("sets");
        }

        function test_shouldNotCoverALongNumber() {
            setup.cameraWorkspace.AddSets(1000);
            tryVerify(() => isInSight("1000"));

            const number = findChild(findTile("1000"), "number");
            const badge = findChild(findTile("1000"), "badge");
            verify(number.x + number.paintedWidth <= badge.x, `${number.x + number.paintedWidth} before ${badge.x}`);
            save("thousand");
        }

        function test_shouldJudgeEachSetByAColor() {
            for (const kind of ["good", "missing", "unmeasured", "late"])
                setup.cameraWorkspace.AddSet(kind);
            settle();

            const shot = grabImage(strip);
            const getColor = badge => {
                const edge = badge.mapToItem(strip, 2, badge.height / 2);
                const redness = shot.red(edge.x, edge.y) - shot.green(edge.x, edge.y);
                return redness > 10 ? "red" : redness < -10 ? "green" : "grey";
            };
            compare(setup.FindItems(strip, "badge").map(getColor), ["green", "red", "grey", "red"]);
        }

        function test_shouldDrawMissingCamerasInAnotherColor() {
            setup.cameraWorkspace.AddSet("good");
            setup.cameraWorkspace.AddSet("missing");
            settle();

            const shot = grabImage(strip);
            const isRed = cell => {
                const corner = cell.mapToItem(strip, cell.width - 6, 6);
                return shot.red(corner.x, corner.y) > shot.blue(corner.x, corner.y);
            };
            const hasPart = cell => {
                const middle = cell.mapToItem(strip, cell.width / 2, cell.height / 2);
                return shot.green(middle.x, middle.y) > 100;
            };
            const [good, missing] = getTiles().map(tile => setup.FindItems(tile, "camera"));
            compare(good.map(isRed), [false, false, false, false]);
            compare(good.map(hasPart), [true, true, true, true]);
            compare(missing.map(isRed), [false, false, true, false]);
            compare(missing.map(hasPart), [true, true, false, true]);
        }

        function test_shouldArrangeTheCamerasInTwoColumnsOrThree() {
            for (let count = 1; count <= 9; ++count)
                setup.cameraWorkspace.AddSetOf(count);

            const arrangements = getTiles().map(tile => {
                const cells = setup.FindItems(tile, "camera");
                // The picture is 76 x 44 and cuts off what is beyond.
                const right = Math.max(...cells.map(cell => cell.x + cell.width));
                const bottom = Math.max(...cells.map(cell => cell.y + cell.height));
                verify(right <= 77 && (right >= 76 || cells.length === 1), `right edge at ${right}`);
                verify(bottom >= 44 && bottom <= 45, `lower edge at ${bottom}`);
                return [new Set(cells.map(cell => cell.x)).size, new Set(cells.map(cell => cell.y)).size];
            });
            compare(arrangements, [[1, 1], [2, 1], [2, 2], [2, 2], [3, 2], [3, 2], [3, 3], [3, 3], [3, 3]]);
            save("counts");
        }

        function test_shouldTellAboutAllSetsAboveThem() {
            setup.cameraWorkspace.AddSet("good");
            compare(setup.GetTexts(findChild(strip, "head")), ["동시 촬영 묶음 1개", "촬영 시각의 차이 가장 큰 값 0.34ms · 목표 1ms 이하"]);

            setup.cameraWorkspace.AddSet("late");
            setup.cameraWorkspace.AddSet("split");
            compare(setup.GetTexts(findChild(strip, "head")), ["동시 촬영 묶음 3개", "촬영 시각의 차이 가장 큰 값 1.20ms · 목표 1ms 이하 · 시계가 다른 카메라 사이는 재지 못함"]);
        }

        function test_shouldKeepTheTextsAboveTheSetsApartInANarrowWindow() {
            strip.width = 1080;
            setup.cameraWorkspace.AddSet("split");
            setup.cameraWorkspace.AddSets(99);
            settle();

            const count = findChild(strip, "countText");
            const worst = findChild(strip, "worstText");
            verify(worst.x - (count.x + count.width) >= 12, `${worst.x} after ${count.x + count.width}`);
            compare(worst.x + worst.width, 1080 - 12);
            save("narrow");
        }

        function test_shouldTellHowToMakeTheFirstSet() {
            const texts = ["동시 촬영 묶음 0개", "「동시 촬영」을 누르면 연결한 카메라 모두로 같은 순간을 찍어 여기에 묶음으로 보여줍니다."];
            compare(setup.GetTexts(strip), texts);
            save("empty");

            setup.cameraWorkspace.AddSet("good");
            settle();
            verify(!setup.GetTexts(strip).includes(texts[1]));

            setup.cameraWorkspace.ClearSets();
            settle();
            compare(setup.GetTexts(strip), texts);
        }

        function test_shouldViewThePressedSet() {
            setup.cameraWorkspace.AddSets(3);
            compare(getFramed(), []);

            mouseClick(findTile("003"));
            compare(sets.viewedIndex, 2);
            compare(getFramed(), ["003"]);
            save("viewed");

            mouseClick(findTile("001"));
            compare(sets.viewedIndex, 0);
            compare(getFramed(), ["001"]);

            // The live videos come back.
            setup.cameraWorkspace.AddSet("good");
            compare(getFramed(), []);
        }

        function test_shouldBeginAtTheLeft() {
            setup.cameraWorkspace.AddSets(2);

            // The strip would have moved by then.
            wait(100);
            compare(findTile("001").mapToItem(strip, 0, 0).x, 12);
            verify(isInSight("002"));
        }

        function test_shouldMoveToANewSet() {
            setup.cameraWorkspace.AddSets(100);
            tryVerify(() => isInSight("100"));
            verify(!isInSight("001"));
            save("hundred");

            // A person looks at the first sets meanwhile.
            mouseWheel(strip, 100, 60, 100000, 0);
            tryVerify(() => isInSight("001"));
            verify(!isInSight("100"));

            setup.cameraWorkspace.AddSet("good");
            tryVerify(() => isInSight("101"));
        }

        function test_shouldMakeOnlyTheTilesThatCanBeSeen() {
            setup.cameraWorkspace.AddSets(100);
            tryVerify(() => isInSight("100"));

            // 14 tiles fill the strip, and the list makes a few more in advance.
            const count = getTiles().length;
            verify(count >= 14 && count <= 25, `${count} tiles`);
        }
    }
}
