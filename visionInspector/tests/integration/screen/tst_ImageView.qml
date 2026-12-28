import QtQuick
import QtTest
import VisionInspector

Item {
    height: 558
    width: 1002

    ImageView {
        id: view

        cameraCount: 0
        imageCount: setup.list.rowCount()
        liveMode: false
        searchingCameras: false
        selection: setup.selection
    }

    Component {
        id: viewComponent

        ImageView {
            cameraCount: 0
            height: 200
            imageCount: 1
            liveMode: false
            searchingCameras: false
            selection: setup.selection
            width: 200
        }
    }

    TestCase {
        name: "ImageView"
        when: windowShown

        function init() {
            setup.SetReadDelay(0);
            view.width = 1002;
            view.height = 558;
            view.liveMode = false;
            setup.ShowExamples();
        }

        function getPicture() {
            return findChild(view, "picture");
        }

        // Wait until the selected image, or that it cannot be read, is shown.
        function waitForSelected() {
            tryVerify(() => view.unreadable || getPicture().shownSource === setup.selection.source);
        }

        function select(index) {
            setup.selection.Select(index);
            waitForSelected();
        }

        // Find the first and the last position where a condition holds, on a line of 0 to `length`.
        function findRange(length, holds) {
            let range = {
                "first": -1,
                "last": -1
            };
            for (let position = 0; position < length; ++position) {
                if (!holds(position))
                    continue;

                if (range.first < 0)
                    range.first = position;

                range.last = position + 1;
            }

            return range;
        }

        function test_shouldDrawTheRegionAroundItsPixels_data() {
            return [
                {
                    "tag": "small image in a wide view",
                    "imageSize": Qt.size(80, 60),
                    "square": Qt.rect(35, 15, 20, 20),
                    "viewWidth": 1002
                },
                {
                    "tag": "small image in a high view",
                    "imageSize": Qt.size(80, 60),
                    "square": Qt.rect(24, 20, 20, 20),
                    "viewWidth": 400
                },
                {
                    "tag": "large image in a wide view",
                    "imageSize": Qt.size(4096, 3000),
                    "square": Qt.rect(1900, 700, 1000, 1000),
                    "viewWidth": 1002
                },
                {
                    "tag": "large image in a high view",
                    "imageSize": Qt.size(4096, 3000),
                    "square": Qt.rect(1200, 1100, 1000, 1000),
                    "viewWidth": 400
                }
            ];
        }

        // The white square lies over the middle of the image and shows where the image is. The region goes along the outermost pixels of its upper half.
        function test_shouldDrawTheRegionAroundItsPixels(data) {
            view.width = data.viewWidth;
            setup.ShowSquare(data.imageSize, data.square);
            tryVerify(() => setup.FindItems(view, "region").length === 1);
            const shot = grabImage(view);
            const isWhite = (x, y) => shot.green(x, y) > 128;
            const isLine = (x, y) => shot.red(x, y) - shot.green(x, y) > 100;

            const middle = view.width / 2;
            const bottom = findRange(view.height, y => isWhite(middle, y)).last;
            const across = findRange(view.width, x => isWhite(x, bottom - 5));
            const scale = (across.last - across.first) / data.square.width;
            const upperHalf = Math.round(bottom - 0.75 * scale * data.square.height);
            const outlineX = findRange(view.width, x => isLine(x, upperHalf));
            const outlineY = findRange(view.height, y => isLine(middle, y));

            const lineWidth = 3;
            const halfPixel = scale / 2;
            const top = bottom - scale * data.square.height;
            fuzzyCompare(outlineX.first + lineWidth / 2, across.first + halfPixel, 1.5, "left");
            fuzzyCompare(outlineX.last - lineWidth / 2, across.last - halfPixel, 1.5, "right");
            fuzzyCompare(outlineY.first + lineWidth / 2, top + halfPixel, 1.5, "top");
            fuzzyCompare(outlineY.last - lineWidth / 2, (top + bottom) / 2 - halfPixel, 1.5, "bottom");
        }

        function test_shouldShowAnImageThatIsSelectedFromTheStart() {
            select(0);

            const second = createTemporaryObject(viewComponent, view.parent);

            tryVerify(() => setup.FindItems(second, "region").length === 7);
        }

        function test_shouldDrawEveryRegionWithItsNumber() {
            select(0);

            compare(setup.FindItems(view, "region").length, 7);
            compare(setup.GetTexts(view), ["color/000.png", "1", "2", "3", "4", "5", "6", "7"]);
        }

        function test_shouldPutTheNumberNextToTheRegion() {
            setup.ShowSquare(Qt.size(80, 60), Qt.rect(20, 20, 20, 20));
            tryVerify(() => setup.FindItems(view, "regionNumber").length === 1);

            // The image is 744 wide in the middle of the view, 9.3 for each pixel.
            const number = setup.FindItems(view, "regionNumber")[0];
            fuzzyCompare(number.x + number.width, 129 + 20.5 * 9.3, 1);
            fuzzyCompare(number.y + number.height, 20.5 * 9.3, 1);
        }

        function test_shouldKeepTheNumberInTheView() {
            view.width = 744;
            setup.ShowSquare(Qt.size(80, 60), Qt.rect(0, 0, 20, 20));
            tryVerify(() => setup.FindItems(view, "regionNumber").length === 1);

            const number = setup.FindItems(view, "regionNumber")[0];
            verify(number.x >= 0);
            verify(number.y >= 0);
            // The number lies over the name of the image, and this point is in both, next to the digit.
            verify(grabImage(view).red(24, 20) > 200, "The name does not cover the number");
        }

        function test_shouldNotDrawRegionsOnTheImageBefore() {
            select(1);
            setup.SetReadDelay(200);

            setup.selection.Select(0);

            compare(setup.FindItems(view, "region").length, 0);
            tryCompare(getPicture(), "status", Image.Loading);
            compare(setup.FindItems(view, "region").length, 0);
            tryVerify(() => setup.FindItems(view, "region").length === 7);
            compare(getPicture().status, Image.Ready);
        }

        function test_shouldShowTheImageBeforeWhileTheNextOneIsRead() {
            select(1);
            setup.SetReadDelay(200);

            setup.selection.Select(2);

            tryCompare(getPicture(), "status", Image.Loading);
            verify(grabImage(view).green(501, 150) > 100, "The nut can be seen");
        }

        function test_shouldKeepTheRegionsWhileTheViewChangesItsSize() {
            select(0);
            setup.SetReadDelay(200);

            view.width = 900;

            compare(getPicture().status, Image.Loading);
            compare(setup.FindItems(view, "region").length, 7);
        }

        function test_shouldReadALargeImageOnlyAsLargeAsTheView() {
            setup.ShowSquare(Qt.size(4096, 3000), Qt.rect(0, 0, 1000, 1000));
            waitForSelected();

            compare(getPicture().implicitHeight, 558);
        }

        function test_shouldShowNewImagesDuringAnInspectionThatIsFasterThanTheReads() {
            setup.ShowUninspected(100);
            setup.SetReadDelay(100);

            let shown = new Set();
            for (let index = 0; index < 20; ++index) {
                setup.Judge(index);
                wait(50);
                shown.add(String(getPicture().shownSource));
            }

            verify(shown.size >= 5, `${shown.size} images`);
            tryVerify(() => getPicture().shownSource === setup.selection.source);
            compare(setup.selection.index, 19);
        }

        function test_shouldNotDrawRegionsWithoutTheirImage() {
            select(1);
            setup.RemoveImage(0);

            select(0);

            tryCompare(getPicture(), "status", Image.Error);
            compare(setup.GetTexts(view), ["이 파일을 읽지 못했습니다", "color/000.png"]);
            compare(setup.FindItems(view, "region").length, 0);

            setup.selection.Select(1);
            compare(setup.GetTexts(view), ["good/000.png"]);
        }

        function test_shouldNotDrawRegionsWithoutTheirImageWhileTheViewChangesItsSize() {
            select(1);
            setup.RemoveImage(0);
            select(0);
            tryCompare(getPicture(), "status", Image.Error);
            setup.SetReadDelay(200);

            view.width = 900;

            compare(getPicture().status, Image.Loading);
            compare(setup.FindItems(view, "region").length, 0);
        }

        function test_shouldShowTheMessageAtOnceWhileAnotherImageIsRead() {
            select(2);
            setup.SetReadDelay(200);
            setup.selection.Select(1);
            tryCompare(getPicture(), "status", Image.Loading);

            setup.selection.Select(3);

            compare(setup.GetTexts(view)[0], "이 파일을 읽지 못했습니다");
            verify(grabImage(view).green(501, 150) < 50, "No image can be seen");
        }

        function test_shouldShowTheNameAsItIs() {
            setup.ShowNamed("a<b>b/part<b>1.png");
            compare(setup.GetTexts(view), ["a<b>b/part<b>1.png"]);

            setup.RemoveImage(0);
            view.width = 900;
            tryCompare(getPicture(), "status", Image.Error);
            compare(setup.GetTexts(view), ["이 파일을 읽지 못했습니다", "a<b>b/part<b>1.png"]);
        }

        function test_shouldTellWhatIsShown_data() {
            return [
                {
                    "tag": "ok",
                    "index": 1,
                    "texts": ["good/000.png"]
                },
                {
                    "tag": "no-reference",
                    "index": 2,
                    "texts": ["bent/000.png", "검사 기준 없음 · 판정하지 않았습니다"]
                },
                {
                    "tag": "unreadable",
                    "index": 3,
                    "texts": ["이 파일을 읽지 못했습니다", "scratch/000.png", "이 이미지는 건너뛰고 다음 이미지를 검사했습니다."]
                },
                {
                    "tag": "not-inspected",
                    "index": 4,
                    "texts": ["scratch/001.png"]
                },
                {
                    "tag": "part-not-found",
                    "index": 7,
                    "texts": ["flip/000.png"]
                },
                {
                    "tag": "not inspected and unreadable",
                    "index": 8,
                    "texts": ["이 파일을 읽지 못했습니다", "scratch/003.png"]
                }
            ];
        }

        function test_shouldTellWhatIsShown(data) {
            select(data.index);

            compare(setup.GetTexts(view), data.texts);
        }

        function test_shouldTakeTheImageAwayWhenTheNextOneCannotBeRead_data() {
            return [
                {
                    "tag": "inspected",
                    "index": 3
                },
                {
                    "tag": "not inspected",
                    "index": 8
                }
            ];
        }

        function test_shouldTakeTheImageAwayWhenTheNextOneCannotBeRead(data) {
            select(1);
            verify(grabImage(view).green(501, 150) > 100, "The nut can be seen");

            select(data.index);

            verify(grabImage(view).green(501, 150) < 50, "The nut is gone");
        }

        function test_shouldTellWhatToDoWithoutAnImage() {
            setup.ShowUninspected(0);
            view.imageCount = 0;
            compare(setup.GetTexts(view), ["검사할 이미지가 없습니다", "1. 「검사 기준 만들기」로 정상 이미지에서 검사 기준을 만듭니다.\n2. 「폴더 선택」으로 검사할 이미지 폴더를 고릅니다.\n3. 「시작」을 누릅니다."]);

            view.imageCount = 115;
            compare(setup.GetTexts(view), ["이미지 115장을 검사할 준비가 됐습니다", "「시작」을 누르면 차례로 검사합니다."]);
        }

        function test_shouldTellWhatToDoWithoutACapturedImage_data() {
            return [
                {
                    "tag": "searching",
                    "searching": true,
                    "cameraCount": 0,
                    "texts": ["찍은 이미지가 없습니다", "카메라를 찾으면 여기에 찍은 이미지가 나옵니다."]
                },
                {
                    "tag": "no camera",
                    "searching": false,
                    "cameraCount": 0,
                    "texts": ["카메라가 없습니다", "카메라를 찾으면 여기에 찍은 이미지가 나옵니다."]
                },
                {
                    "tag": "camera",
                    "searching": false,
                    "cameraCount": 1,
                    "texts": ["찍은 이미지가 없습니다", "「시작」을 누르면 한 장씩 찍어 검사합니다."]
                }
            ];
        }

        function test_shouldTellWhatToDoWithoutACapturedImage(data) {
            setup.ShowUninspected(0);
            view.imageCount = 0;
            view.liveMode = true;
            view.searchingCameras = data.searching;
            view.cameraCount = data.cameraCount;

            compare(setup.GetTexts(view), data.texts);
        }

        function test_shouldKeepTheNameInTheView() {
            view.width = 100;
            select(1);

            const name = findChild(view, "caption");
            verify(name.x + name.width <= 90);
        }
    }
}
