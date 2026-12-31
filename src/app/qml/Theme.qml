pragma Singleton
import QtQuick

QtObject {
    readonly property color window: "#121417"
    readonly property color panel: "#1c1f24"
    readonly property color raised: "#2a2e35"
    readonly property color line: "#3a3f49"
    readonly property color text: "#e8eaed"
    readonly property color quiet: "#a3a9b3"
    readonly property color accent: "#4c9ffe"
    readonly property color warning: "#f0b35a"
    readonly property color clip: "#27507d"      // the clip on the timeline
    readonly property color photo: "#8a5546"     // a photo there
    readonly property color looking: "#4d4380"   // a clip on its own, not on the timeline
    readonly property color follow: "#3f9d78"    // the part that follows a subject
    readonly property color speech: "#b0703a"    // where someone speaks
    readonly property color speech2: "#a8507e"   // the second person
    readonly property color highlight: "#a08a2e" // a moment worth showing
    readonly property color title: "#8a5a8f"
    readonly property color music: "#2f7f86"
    readonly property color sound: "#4f7f3a"     // the sound of a clip, on a row of its own
    readonly property color beat: "#ffe08a"
    readonly property color playhead: "#ff6259"
    readonly property int gap: 12
    // What the person can mark things on the timeline with. The ids are saved in projects.
    readonly property var labels: [
        { id: "red", name: qsTr("Red"), color: "#94403c" }, { id: "orange", name: qsTr("Orange"), color: "#99592a" },
        { id: "yellow", name: qsTr("Yellow"), color: "#84731f" }, { id: "green", name: qsTr("Green"), color: "#3e7a45" },
        { id: "teal", name: qsTr("Teal"), color: "#23777a" }, { id: "purple", name: qsTr("Purple"), color: "#6a4b9c" },
        { id: "pink", name: qsTr("Pink"), color: "#974a78" }, { id: "grey", name: qsTr("Grey"), color: "#5b616b" }
    ]
    function labelled(id, otherwise) { return labels.find(l => l.id === id)?.color ?? otherwise }
}
