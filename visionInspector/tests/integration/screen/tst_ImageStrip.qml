import QtQuick
import QtTest
import VisionInspector

// The three parts that show the images, in the places that they have in the window.
Item {
    id: main

    height: 656
    width: 1318

    ImageView {
        id: view

        anchors {
            bottom: strip.top
            left: parent.left
            right: panel.left
            rightMargin: 9
            top: parent.top
        }
        cameraCount: 0
        imageCount: strip.count
        liveMode: strip.liveMode
        searchingCameras: false
        selection: setup.selection
    }

    VerdictPanel {
        id: panel

        anchors {
            margins: 8
            right: parent.right
            top: parent.top
        }
        selection: setup.selection
        width: 299
    }

    ImageStrip {
        id: strip

        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }
        list: setup.list
        liveMode: false
        readingLargeImage: view.reading
        selection: setup.selection
    }

    TestCase {
        name: "ImageStrip"
        when: windowShown

        function init() {
            setup.SetReadDelay(0);
        }

        // Find the tile of a line, or nothing when the strip did not make it.
        function findTile(index) {
            return setup.FindItems(strip, "tile").find(tile => tile.index === index);
        }

        // Tell how far the middle of a tile is from the middle of the strip.
        function measureOffset(index) {
            const tile = findTile(index);
            return tile.mapToItem(strip, tile.width / 2, 0).x - strip.width / 2;
        }

        function isShown(index) {
            const picture = findChild(view, "picture");
            return setup.selection.index === index && picture.status === Image.Ready && picture.shownSource === findTile(index).thumbnail;
        }

        function test_shouldShowTheVerdictOfEachImage() {
            setup.ShowExamples();

            const texts = setup.FindItems(strip, "tile").map(tile => setup.GetTexts(tile));
            compare(texts, [["001", "NG"], ["002", "OK"], ["003", "–"], ["읽지\n못함", "004"], ["005"], ["놓침", "006", "OK"], ["잘못 봄", "007", "NG"], ["놓침", "008", "–"], ["009"]]);
        }

        function test_shouldFadeImagesThatAreNotInspected() {
            setup.ShowExamples();

            // A corner of the image, which is dark.
            const shot = grabImage(main);
            const inspected = findTile(1).mapToItem(main, 10, 50);
            const waiting = findTile(4).mapToItem(main, 10, 50);
            verify(shot.green(inspected.x, inspected.y) < 50);
            verify(shot.green(waiting.x, waiting.y) > 100);
        }

        // The pictures are for a person to look at.
        function test_shouldLookLikeTheMockup_data() {
            return [
                {
                    "tag": "ng",
                    "index": 0
                },
                {
                    "tag": "ok",
                    "index": 1
                },
                {
                    "tag": "no-reference",
                    "index": 2
                },
                {
                    "tag": "unreadable",
                    "index": 3
                },
                {
                    "tag": "not-inspected",
                    "index": 4
                },
                {
                    "tag": "false-alarm",
                    "index": 6
                }
            ];
        }

        function test_shouldLookLikeTheMockup(data) {
            setup.ShowExamples();
            setup.selection.Select(data.index);

            save(data.tag);
        }

        function test_shouldTellTheNameUnderThePointer_data() {
            return [
                {
                    "tag": "ok",
                    "index": 1,
                    "text": "good/000.png"
                },
                {
                    "tag": "not judged",
                    "index": 2,
                    "text": "bent/000.png · 판정 안 함"
                }
            ];
        }

        function test_shouldTellTheNameUnderThePointer(data) {
            setup.ShowExamples();
            waitForRendering(strip);

            mouseMove(findTile(data.index));

            const toolTip = findChild(findTile(data.index), "toolTip");
            tryVerify(() => toolTip.opened);
            compare(setup.GetTexts(toolTip.contentItem.parent), [data.text]);
            save("tool-tip");
            mouseMove(view);
        }

        function test_shouldShowTheNameUnderThePointerAsItIs() {
            setup.ShowNamed("a<b>b/part<b>1.png");
            waitForRendering(strip);

            mouseMove(findTile(0));

            const toolTip = findChild(findTile(0), "toolTip");
            tryVerify(() => toolTip.opened);
            compare(setup.GetTexts(toolTip.contentItem.parent), ["a<b>b/part<b>1.png"]);
            mouseMove(view);
        }

        function test_shouldBreakANameThatIsLongerThanTheWindow() {
            setup.ShowNamed("a long folder name/".repeat(20) + "000.png");
            waitForRendering(strip);

            mouseMove(findTile(0));

            const toolTip = findChild(findTile(0), "toolTip");
            tryVerify(() => toolTip.opened);
            verify(toolTip.width <= main.width);
            verify(toolTip.contentItem.contentWidth <= toolTip.contentItem.width, `${toolTip.contentItem.contentWidth} in ${toolTip.contentItem.width}`);
            verify(toolTip.contentItem.lineCount > 1);
            save("long-tool-tip");
            mouseMove(view);
        }

        function test_shouldTellThatThereIsNoFolder() {
            setup.ShowUninspected(0);

            compare(setup.GetTexts(strip), ["이미지 폴더를 고르면 여기에 목록이 나옵니다."]);
            save("no-folder");

            strip.liveMode = true;
            compare(setup.GetTexts(strip), ["찍은 이미지가 여기에 차례로 쌓입니다."]);
            strip.liveMode = false;
        }

        function test_shouldShowThePressedImageWithinASecond() {
            setup.ShowUninspected(200);
            setup.SetReadDelay(100);
            const readsBefore = setup.CountReads();

            // The strip moves to tiles whose images it still has to read, one after the other.
            setup.Judge(100);
            const readsAtPress = setup.CountReads();
            verify(readsAtPress - readsBefore < 10, "Most of the 19 tiles still wait for their images");
            mouseClick(findTile(103));

            // The pressed image waits for the image that is read at that moment, and not for the tiles.
            tryVerify(() => isShown(103), 1000);
            verify(setup.CountReads() - readsAtPress <= 8, `${setup.CountReads() - readsAtPress} reads`);
            verify(findTile(103).selected);
            setup.Judge(101);
            compare(setup.selection.index, 103);
        }

        function test_shouldShowNewImagesDuringAnInspectionThatIsFasterThanTheReads() {
            const picture = findChild(view, "picture");
            setup.ShowUninspected(200);
            setup.SetReadDelay(100);

            // From here on, the strip moves and asks for the image of a new tile with each inspected image.
            let shown = new Set();
            for (let index = 50; index < 80; ++index) {
                setup.Judge(index);
                wait(50);
                shown.add(String(picture.shownSource));
            }

            verify(shown.size >= 4, `${shown.size} images`);
            tryVerify(() => isShown(79));
        }

        function test_shouldShowTheImagesOfAllTilesAfterAnInspection() {
            setup.ShowUninspected(200);
            setup.SetReadDelay(100);
            for (let index = 50; index < 60; ++index) {
                setup.Judge(index);
                wait(50);
            }

            setup.SetReadDelay(0);

            const thumbnails = setup.FindItems(strip, "thumbnail");
            verify(thumbnails.length >= 19);
            tryVerify(() => thumbnails.every(thumbnail => thumbnail.status === Image.Ready));
        }

        function test_shouldKeepTheImagesOfTheTilesWhileTheLargeImageIsRead() {
            setup.ShowUninspected(200);
            const thumbnails = setup.FindItems(strip, "thumbnail");
            verify(thumbnails.length >= 19);
            tryVerify(() => thumbnails.every(thumbnail => thumbnail.status === Image.Ready));
            setup.SetReadDelay(200);

            setup.Judge(0);

            tryVerify(() => view.reading);
            verify(thumbnails.every(thumbnail => thumbnail.status === Image.Ready));
        }

        function test_shouldNotMoveThePressedTile() {
            setup.ShowUninspected(200);
            setup.Judge(100);
            waitForRendering(strip);
            const offset = measureOffset(103);

            mouseClick(findTile(103));

            compare(setup.selection.index, 103);
            waitForRendering(strip);
            compare(measureOffset(103), offset);
        }

        function test_shouldFollowTheInspection() {
            setup.ShowUninspected(200);

            setup.Judge(100);
            fuzzyCompare(measureOffset(100), 0, 1);

            setup.Judge(101);
            fuzzyCompare(measureOffset(101), 0, 1);
            save("following");
        }

        function test_shouldStayAtTheSelectedImageAfterANewInspection() {
            setup.ShowUninspected(200);
            setup.Judge(100);

            setup.Reinspect();

            compare(setup.selection.index, 100);
            tryVerify(() => findTile(100) !== undefined);
            fuzzyCompare(measureOffset(100), 0, 1);
        }

        function test_shouldShowTheSelectedImageOfTheOtherMode_data() {
            return [
                {
                    "tag": "at the same place",
                    "index": 100
                },
                {
                    "tag": "at another place",
                    "index": 150
                }
            ];
        }

        function test_shouldShowTheSelectedImageOfTheOtherMode(data) {
            setup.ShowUninspected(200);
            setup.Judge(100);
            setup.ChangeMode();
            setup.ShowUninspected(200);
            setup.Judge(data.index);
            // The strip still has to move for the new list, which must not hide that it does not move for the other mode.
            wait(100);
            fuzzyCompare(measureOffset(data.index), 0, 1);

            setup.ChangeMode();

            compare(setup.selection.index, 100);
            tryVerify(() => findTile(100) !== undefined);
            waitForPolish(strip);
            fuzzyCompare(measureOffset(100), 0, 1);
        }

        function test_shouldMakeOnlyTheTilesThatCanBeSeen() {
            const tiles = findChild(strip, "tiles");
            const readsBefore = setup.CountReads();

            // 19 tiles fill the strip, and the list makes a few more in advance.
            setup.ShowUninspected(100000);
            wait(500);
            compare(strip.count, 100000);
            verify(tiles.contentItem.children.length >= 19);
            verify(tiles.contentItem.children.length <= 30, `${tiles.contentItem.children.length} tiles at the start`);

            setup.Judge(99999);
            save("long-list");
            verify(tiles.contentItem.children.length <= 30, `${tiles.contentItem.children.length} tiles at the end`);
            compare(setup.GetTexts(findTile(99999)), ["100000", "OK"]);
            verify(setup.CountReads() - readsBefore <= 60, `${setup.CountReads() - readsBefore} reads`);
        }

        function save(name) {
            wait(500);
            grabImage(main).save(`${setup.screenshotFolder}/${name}.png`);
        }
    }
}
