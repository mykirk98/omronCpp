import QtQuick
import QtTest
import VisionInspector

Item {
    height: 400
    width: 299

    VerdictPanel {
        id: panel

        selection: setup.selection
        width: parent.width
    }

    TestCase {
        name: "VerdictPanel"
        when: windowShown

        function init() {
            setup.ShowExamples();
        }

        function test_shouldTellTheVerdict_data() {
            return [
                {
                    "tag": "ok",
                    "index": 1,
                    "texts": ["OK", "불량 없음", "정답: 정상 (good 폴더)", "판정이 정답과 같습니다"]
                },
                {
                    "tag": "ng",
                    "index": 6,
                    "texts": ["NG", "불량 1곳", "1", "넓이", "1,809픽셀", "정답: 정상 (good 폴더)", "정상을 불량으로 잘못 봤습니다"]
                },
                {
                    "tag": "no reference",
                    "index": 2,
                    "texts": ["판정 안 함", "검사 기준 없음"]
                },
                {
                    "tag": "part not found",
                    "index": 7,
                    "texts": ["판정 안 함", "부품을 찾지 못함", "정답: 불량 (flip 폴더)", "불량을 놓쳤습니다"]
                },
                {
                    "tag": "unreadable",
                    "index": 3,
                    "texts": ["읽지 못함", "파일을 읽지 못해 검사하지 않았습니다"]
                },
                {
                    "tag": "not inspected",
                    "index": 4,
                    "texts": ["—", "아직 검사하지 않았습니다"]
                }
            ];
        }

        function test_shouldTellTheVerdict(data) {
            setup.selection.Select(data.index);

            compare(setup.GetTexts(panel), ["판정", ...data.texts]);
        }

        function test_shouldListTheLargestRegionsAndCountTheOthers() {
            setup.selection.Select(0);

            const regions = ["1", "넓이", "5,541픽셀", "2", "넓이", "3,631픽셀", "3", "넓이", "2,123픽셀", "4", "넓이", "1,256픽셀", "5", "넓이", "706픽셀"];
            compare(setup.GetTexts(panel), ["판정", "NG", "불량 7곳", ...regions, "외 2곳", "정답: 불량 (color 폴더)", "판정이 정답과 같습니다"]);
        }

        function test_shouldShowTheNameOfTheFolderAsItIs() {
            setup.ShowNamed("a<b>b/000.png");

            compare(setup.GetTexts(panel), ["판정", "OK", "불량 없음", "정답: 불량 (a<b>b 폴더)", "불량을 놓쳤습니다"]);
        }

        function test_shouldBeAsHighAsItsTexts() {
            setup.selection.Select(4);
            const low = panel.height;

            setup.selection.Select(0);

            tryVerify(() => panel.height > low + 5 * 25);
        }
    }
}
