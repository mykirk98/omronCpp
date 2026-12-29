pragma Singleton

import QtQuick

// The colors of the verdicts, and the colors and fonts that several files use. They come from docs/inspection/mockup.html and docs/camera/mockup.html.
QtObject {
    readonly property color accent: "#2563eb"
    readonly property color barBackground: "#e6e9ee"
    readonly property color chrome: "#f4f5f7"
    readonly property color controlLine: "#bfc4cd"
    readonly property color errorBackground: "#fdeceb"
    readonly property color errorInk: "#8c1d15"
    readonly property color errorLine: "#e59c96"
    readonly property color faint: "#8a94a3"
    readonly property color faintLine: "#eef0f3"
    readonly property color idle: "#c3c8d0"
    readonly property color ink: "#1b2230"
    readonly property color line: "#d3d7de"
    readonly property color markBackground: "#ffcf3f"
    readonly property color markInk: "#3d2c00"
    readonly property color muted: "#5d6878"
    readonly property color ng: "#cf362b"
    readonly property color ngBackground: "#fde9e7"
    readonly property color notJudged: "#667085"
    readonly property color notJudgedBackground: "#eceef2"
    readonly property color ok: "#1c8a4a"
    readonly property color okBackground: "#e3f4ea"
    readonly property color panel: "#ffffff"
    readonly property color selectedBackground: "#eaf1ff"
    readonly property color shade: "#7314171c"
    readonly property color statusBackground: "#e9ebef"
    readonly property color view: "#14171c"
    readonly property color viewLabel: "#dfe4ea"
    readonly property color viewText: "#aab2bd"
    readonly property color viewTitle: "#e6eaef"
    readonly property color warningBackground: "#fff5d9"
    readonly property color warningInk: "#684700"
    readonly property color warningLine: "#e3b541"

    readonly property string fixedWidthFont: Qt.platform.os === "osx" ? "Menlo" : "monospace"
    readonly property int smallText: 12
    readonly property int text: 13

    // The colors of a verdict: `ok`, `ng`, or any other kind, which is no judgement.
    function getVerdictColor(kind: string): color {
        return kind === "ok" ? ok : kind === "ng" ? ng : notJudged;
    }

    function getVerdictBackground(kind: string): color {
        return kind === "ok" ? okBackground : kind === "ng" ? ngBackground : notJudgedBackground;
    }
}
