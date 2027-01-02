import QtQuick
import QtTest
import VisionInspector

// The images of a set in the middle of the camera workspace, with the list of sets that the program gives the window.
Item {
    id: root

    property SetView view: null

    height: 580
    width: 744

    Component {
        id: viewComponent

        SetView {
            height: root.height
            width: root.width
        }
    }

    Component {
        id: gridComponent

        VideoGrid {
            anchors.fill: parent
        }
    }

    TestCase {
        id: testCase

        name: "SetView"
        when: windowShown

        function init() {
            failOnWarning(/SetView.qml/);
            setup.SetReadDelay(0);
        }

        function cleanup() {
            root.view = null;
        }

        // Start a program with a set of each kind, and show one of the sets.
        function start(kinds, index) {
            setup.StartCameraProgram("camera-none");
            kinds.forEach(kind => setup.cameraWorkspace.AddSet(kind));
            show(index);
        }

        function show(index) {
            root.view = root.view ?? createTemporaryObject(viewComponent, root, {
                "sets": setup.cameraWorkspace.sets
            });
            root.view.sets.View(index);
            waitForImages();
        }

        // Find the visible parts with a name, once they are where they belong.
        function findAll(name) {
            waitForPolish(root.Window.window);
            return setup.FindItems(root.view, name);
        }

        function find(name) {
            const items = findAll(name);
            compare(items.length, 1, name);
            return items[0];
        }

        function getCells() {
            return findAll("setCell");
        }

        function getPictures() {
            return getCells().map(cell => findChild(cell, "picture"));
        }

        // Wait until every image is on the screen or known to be unreadable.
        function waitForImages() {
            const pictures = getPictures();
            tryVerify(() => pictures.every(picture => picture.status === Image.Ready || picture.status === Image.Error), 30000);
        }

        // Tell whether an image was read just as large as its cell shows it.
        function fits(picture) {
            const inside = picture.implicitWidth <= picture.width && picture.implicitHeight <= picture.height;
            return inside && (picture.implicitWidth >= picture.width - 1 || picture.implicitHeight >= picture.height - 1);
        }

        // Show a set in a small view and make that larger while every image is being read. The pictures of the view let it follow at once, before it can hear that a read has ended.
        function growWhileReading(kind) {
            setup.StartCameraProgram("camera-none");
            setup.cameraWorkspace.AddSet(kind);
            root.view = createTemporaryObject(viewComponent, root, {
                "sets": setup.cameraWorkspace.sets,
                "width": 500
            });
            root.view.sets.View(0);
            grabImage(root);
            const pictures = setup.FindItems(root.view, "setCell").map(cell => findChild(cell, "picture"));
            compare(pictures.map(picture => picture.status), [Image.Loading, Image.Loading, Image.Loading, Image.Loading]);

            root.view.width = root.width;
            grabImage(root);

            return pictures;
        }

        function getArea(item) {
            const place = item.mapToItem(root, 0, 0);
            return Qt.rect(place.x, place.y, item.width, item.height);
        }

        // List the places without repeats, in the order in which they come first.
        function getDistinct(values) {
            return values.filter((value, index) => values.indexOf(value) === index);
        }

        // Read how bright the brightest pixel is on a line through the middle of an area, where every image has a part of its nut.
        function getBrightest(shot, area) {
            let brightest = 0;
            for (let x = Math.ceil(area.x); x < area.right; ++x)
                brightest = Math.max(brightest, shot.green(x, Math.round(area.y + area.height / 2)));

            return brightest;
        }

        // Find where an image that is brighter than the view begins and ends, on a line of `length` pixels through the middle of its cell.
        function findRange(length, getGreen) {
            const positions = Array.from({
                "length": length
            }, (_, position) => position).filter(position => getGreen(position) > 35);
            return {
                "first": positions[0],
                "last": positions[positions.length - 1] + 1
            };
        }

        // The pictures are for a person to look at.
        function save(name) {
            waitForPolish(root.Window.window);
            grabImage(root).save(`${setup.screenshotFolder}/set-view-${name}.png`);
        }

        function test_shouldArrangeACellForEachImage() {
            const names = ["1MP_1", "1MP_2", "5MP_1", "5MP_2", "5MP_10", "12MP_1", "12MP_2", "MODEL-1M (SERIAL8)", "MODEL-1M (SERIAL9)"];
            const expected = [[1, 1], [2, 1], [2, 2], [2, 2], [3, 2], [3, 2], [3, 3], [3, 3], [3, 3]];
            setup.StartCameraProgram("camera-none");

            for (let count = 1; count <= names.length; ++count) {
                setup.cameraWorkspace.AddSetOf(count);
                show(count - 1);
                const areas = getCells().map(getArea);
                const left = getDistinct(areas.map(area => area.x));
                const top = getDistinct(areas.map(area => area.y));

                compare(areas.length, count);
                compare([left.length, top.length], expected[count - 1], `${count} images`);
                // From left to right and then down, in the order of the cameras.
                compare(findAll("nameTag").map(tag => tag.text), names.slice(0, count));
                areas.forEach((area, index) => {
                    compare(area.x, left[index % left.length]);
                    compare(area.y, top[Math.floor(index / left.length)]);
                    fuzzyCompare(area.width, (root.width - 2 * (left.length - 1)) / left.length, 1);
                    fuzzyCompare(area.height, (root.height - 2 * (top.length - 1)) / top.length, 1);
                });
                if (count === 1)
                    save("one");
            }

            save("nine");
        }

        function test_shouldTellTheCameraAndTheSetOfEachImage() {
            start(["good", "good", "good"], 2);

            compare(getCells().map(cell => setup.GetTexts(cell)), ["1MP_1", "5MP_1", "5MP_10", "12MP_1"].map(name => [name, "묶음 003 · 14:03:26.412"]));
            for (const cell of getCells()) {
                const area = getArea(cell);
                const nameArea = getArea(findChild(cell, "nameTag"));
                const captionArea = getArea(findChild(cell, "captionTag"));
                compare(Qt.point(nameArea.x - area.x, nameArea.y - area.y), Qt.point(8, 8));
                compare(Qt.point(area.right - captionArea.right, captionArea.y - area.y), Qt.point(8, 8));
            }
            save("four");
        }

        function test_shouldHaveNoCellForAMissingCamera() {
            start(["missing"], 0);

            compare(findAll("nameTag").map(tag => tag.text), ["1MP_1", "5MP_1", "12MP_1"]);
            compare(getCells().length, 3);
            compare(setup.GetTexts(find("viewedBar"))[0], "묶음 001의 이미지 3장");
            save("missing");
        }

        // The first image is as dark as the view around it.
        function test_shouldShowTheWholeImageInItsRatio() {
            start(["good"], 0);
            const shot = grabImage(root);
            const sizes = [null, Qt.size(2448, 2048), Qt.size(2448, 2048), Qt.size(4096, 3000)];

            getCells().map(getArea).forEach((area, index) => {
                if (index === 0)
                    return;

                const scale = Math.min(area.width / sizes[index].width, area.height / sizes[index].height);
                const width = scale * sizes[index].width;
                const height = scale * sizes[index].height;
                const across = findRange(area.width, x => shot.green(area.x + x, area.y + Math.round(area.height / 2)));
                const down = findRange(area.height, y => shot.green(area.x + Math.round(area.width / 2), area.y + y));
                fuzzyCompare(across.first, (area.width - width) / 2, 1.5, `left of ${index}`);
                fuzzyCompare(across.last, (area.width + width) / 2, 1.5, `right of ${index}`);
                fuzzyCompare(down.first, (area.height - height) / 2, 1.5, `top of ${index}`);
                fuzzyCompare(down.last, (area.height + height) / 2, 1.5, `bottom of ${index}`);
            });
        }

        function test_shouldTellWhichImageCannotBeRead() {
            ignoreWarning(/Failed to get image from provider/);
            start(["broken"], 0);

            const caption = "묶음 001 · 14:03:12.412";
            compare(getCells().map(cell => setup.GetTexts(cell)), [["1MP_1", caption], ["5MP_1", caption], ["읽지 못함", "5MP_10", caption], ["12MP_1", caption]]);
            const shot = grabImage(root);
            compare(getCells().map(cell => getBrightest(shot, getArea(cell)) > 100), [true, true, true, true]);
            save("broken");
        }

        function test_shouldGoBackToTheLiveVideosWithTheButton() {
            start(["good", "good", "good"], 2);
            const bar = find("viewedBar");
            compare(setup.GetTexts(bar), ["묶음 003의 이미지 4장", "실시간으로"]);
            compare(getArea(bar).bottom, root.height - 12);
            fuzzyCompare(getArea(bar).x + bar.width / 2, root.width / 2, 1);

            mouseClick(find("liveButton"));

            compare(root.view.sets.viewedIndex, -1);
            compare(getCells().length, 0);
            compare(findAll("viewedBar").length, 0);
        }

        // A key that is pressed next would otherwise go to a button that nobody sees.
        function test_shouldNotKeepTheKeyboardWithoutASet() {
            start(["good"], 0);
            const button = find("liveButton");
            keyClick(Qt.Key_Tab);
            verify(button.activeFocus);

            keyClick(Qt.Key_Space);

            compare(root.view.sets.viewedIndex, -1);
            verify(!button.activeFocus);
        }

        // The other workspace hides this one.
        function test_shouldNotKeepTheKeyboardWhileHidden() {
            start(["good"], 0);
            const button = find("liveButton");
            keyClick(Qt.Key_Tab);
            verify(button.activeFocus);

            root.view.visible = false;

            verify(!button.activeFocus);
        }

        function test_shouldNotShowTheImagesOfTheSetBefore() {
            start(["good", "good"], 0);
            const areas = getCells().map(getArea);
            const before = grabImage(root);
            compare(areas.map(area => getBrightest(before, area) > 100), [true, true, true, true]);

            root.view.sets.View(1);
            // At once, before the window can hear that an image was read.
            const after = grabImage(root);
            const texts = setup.GetTexts(root.view);

            compare(areas.map(area => getBrightest(after, area) > 50), [false, false, false, false]);
            compare(texts.filter(text => text.includes("001")), []);
            compare(texts.filter(text => text === "묶음 002 · 14:03:19.412").length, 4);
            waitForImages();
        }

        function test_shouldLetGoOfTheImagesOfTheSetBefore() {
            start(["good", "good"], 0);
            const count = setup.CountReads();

            show(1);
            compare(setup.CountReads(), count + 4);
            show(0);

            compare(setup.CountReads(), count + 8);
        }

        // An image of a camera is far larger than its cell.
        function test_shouldReadEachImageOnceAndOnlyAsLargeAsItsCell() {
            setup.StartCameraProgram("camera-none");
            setup.cameraWorkspace.AddSet("good");
            const count = setup.CountReads();

            show(0);

            compare(setup.CountReads(), count + 4);
            verify(getPictures().every(fits));
        }

        function test_shouldReadTheImagesAgainOnlyAfterTheSizeStaysTheSame() {
            start(["good"], 0);
            const pictures = getPictures();
            const count = setup.CountReads();
            const begin = Date.now();
            let last = begin;
            let longestStep = 0;
            let keptImages = true;

            while (last - begin < 600) {
                root.view.width -= 1;
                wait(10);
                keptImages = keptImages && pictures.every(picture => picture.status === Image.Ready);
                const now = Date.now();
                longestStep = Math.max(longestStep, now - last);
                last = now;
            }

            tryVerify(() => pictures.every(picture => picture.status === Image.Ready && picture.implicitWidth <= picture.width), 30000);
            // A busy computer can hold the changes up for so long that the size seems to stay the same.
            if (longestStep < 100) {
                verify(keptImages, "No image is read while the size changes");
                compare(setup.CountReads(), count + 4);
            }
        }

        function test_shouldShowTheImagesWhileTheyAreReadAgain() {
            start(["good"], 0);
            const pictures = getPictures();
            setup.SetReadDelay(200);

            root.view.width = 700;
            // A busy computer can miss the moment, and then the images are there again.
            tryVerify(() => pictures.some(picture => picture.status === Image.Loading) || pictures.every(fits), 30000);

            const shot = grabImage(root);
            compare(getCells().map(cell => getBrightest(shot, getArea(cell)) > 100), [true, true, true, true]);
            waitForImages();
        }

        function test_shouldReadTheImagesAgainWhenTheSizeChangesDuringTheFirstRead() {
            const pictures = growWhileReading("good");

            tryVerify(() => pictures.every(picture => picture.status === Image.Ready && fits(picture)), 30000);
        }

        // The text that tells so would vanish for a moment.
        function test_shouldNotReadAnImageAgainThatTurnsOutToBeUnreadable() {
            ignoreWarning(/Failed to get image from provider/);
            const pictures = growWhileReading("broken");
            const statuses = [];
            pictures[2].statusChanged.connect(() => statuses.push(pictures[2].status));

            tryVerify(() => pictures.every((picture, index) => index === 2 || (picture.status === Image.Ready && fits(picture))), 30000);

            tryCompare(pictures[2], "status", Image.Error, 30000);
            // On a busy computer the image can be read for the new size before the first read has ended, but not after that.
            compare(statuses.slice(statuses.indexOf(Image.Error)), [Image.Error]);
        }

        function test_shouldNotReadAnUnreadableImageAgain() {
            ignoreWarning(/Failed to get image from provider/);
            start(["broken"], 0);
            const pictures = getPictures();
            const count = setup.CountReads();

            root.view.width = 700;
            tryVerify(() => pictures.every((picture, index) => index === 2 || (picture.status === Image.Ready && picture.implicitWidth <= picture.width)), 30000);

            compare(pictures[2].status, Image.Error);
            compare(setup.CountReads(), count + 3);
        }

        function test_shouldKeepTheNameBesideTheCaption() {
            start(["good"], 0);

            root.view.width = 400;

            for (const cell of getCells())
                verify(getArea(findChild(cell, "nameTag")).right + 8 <= getArea(findChild(cell, "captionTag")).x);
        }

        // Nothing but the images and the texts changes when a person looks at a set and goes back.
        function test_shouldLookLikeTheVideos() {
            const grid = createTemporaryObject(gridComponent, root, {
                "cameraDesk": setup.StartCameraProgram("camera-grid").cameraDesk
            });
            waitForPolish(root.Window.window);
            const videos = setup.FindItems(grid, "videoCell");
            const videoAreas = videos.map(getArea);
            const videoNames = videos.map(cell => findChild(cell, "nameTag"));
            const videoRates = videos.map(cell => findChild(cell, "rateTag"));
            const gap = Qt.point(videoAreas[0].right, videoAreas[0].y + 100);
            const videoShot = grabImage(root);
            grid.visible = false;
            setup.cameraWorkspace.AddSet("good");

            show(0);

            const shot = grabImage(root);
            const cells = getCells();
            compare(cells.map(getArea), videoAreas);
            cells.forEach((cell, index) => {
                const name = findChild(cell, "nameTag");
                const caption = findChild(cell, "captionTag");
                compare(name.text, videoNames[index].text);
                compare(name.font, videoNames[index].font);
                compare([getArea(name).x, getArea(name).y, name.height], [getArea(videoNames[index]).x, getArea(videoNames[index]).y, videoNames[index].height]);
                compare(caption.font, videoRates[index].font);
                compare([getArea(caption).right, getArea(caption).y, caption.height], [getArea(videoRates[index]).right, getArea(videoRates[index]).y, videoRates[index].height]);
            });
            compare(shot.pixel(gap.x, gap.y), videoShot.pixel(gap.x, gap.y));
            verify(!Qt.colorEqual(shot.pixel(gap.x, gap.y), Theme.view), "The gap is darker than the cells");
        }
    }
}
