import QtQuick
import QtTest
import VisionInspector

Rectangle {
    id: main

    color: "white"
    height: 160
    width: 315

    ReferencePanel {
        id: panel

        canCreate: true
        liveMode: false
        reference: setup.reference
        width: 299
        x: 8
        y: 8
    }

    SignalSpy {
        id: createRequested

        signalName: "createRequested"
        target: panel
    }

    TestCase {
        name: "ReferencePanel"
        when: windowShown

        function init() {
            panel.canCreate = true;
            panel.liveMode = false;
            setup.ShowReference("");
            createRequested.clear();
        }

        function test_shouldTellThatThereIsNoReference() {
            compare(setup.GetTexts(panel), ["검사 기준 · 데이터셋 모드용", "없음 · 이 모드에서는 판정하지 않습니다", "검사 기준 만들기"]);
            save("no-reference-panel");
        }

        function test_shouldTellWhatTheReferenceWasMadeFrom() {
            setup.ShowReference("금속 너트");

            compare(setup.GetTexts(panel), ["검사 기준 · 데이터셋 모드용", "금속 너트", "정상 이미지 220장 · 2026-12-27 12:40", "검사 기준 만들기"]);
            save("reference-panel");
        }

        function test_shouldTellTheModeThatTheReferenceIsFor() {
            panel.liveMode = true;

            compare(setup.GetTexts(panel)[0], "검사 기준 · 실시간 캡처 모드용");
        }

        function test_shouldShowTheNameAsItWasTyped() {
            setup.ShowReference("금속 너트");
            waitForRendering(panel);
            const height = panel.height;

            // It is neither formatted nor allowed to push the button out of the window.
            setup.ShowReference("<h1>너트</h1>" + "아주 긴 이름 ".repeat(50));

            tryCompare(panel, "height", height + 16);
            compare(setup.GetTexts(panel)[1].slice(0, 11), "<h1>너트</h1>");
            save("long-name-panel");
        }

        function test_shouldAskForANewReference() {
            mouseClick(findChild(panel, "createButton"));

            compare(createRequested.count, 1);
        }

        function test_shouldNotAskForANewReferenceWhenItCannotBeMade() {
            panel.canCreate = false;

            mouseClick(findChild(panel, "createButton"));

            compare(createRequested.count, 0);
        }

        function save(name) {
            waitForRendering(main, 500);
            grabImage(main).save(`${setup.screenshotFolder}/${name}.png`);
        }
    }
}
