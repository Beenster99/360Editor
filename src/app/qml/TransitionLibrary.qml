import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The transitions, to click or to drag onto a cut. A click puts one on the cut nearest the playhead.
Item {
    id: root
    required property var timeline  // for the cuts: see LibraryDrop
    signal carried(var thing, real x, real y)
    signal dropped(bool put)
    property int kind: 1  // the one used last, and how long
    property real seconds: 1
    property string note
    // Where a click would put a transition; -1 for nowhere.
    readonly property int cut: { project.now; return timeline.library.nearestCut(project.now, false) }
    readonly property int there: cut < 0 ? 0 : timeline.library.kindAt(cut)
    onCutChanged: note = ""

    function use(t) {
        const at = timeline.library.nearestCut(project.now, t.ends ?? false)
        kind = t.kind
        note = at >= 0 ? "" : project.previewing ? qsTr("Go back to the timeline first.") : qsTr("This needs two clips next to each other on the timeline.")
        if (at >= 0) timeline.library.putTransition(at, t.kind, seconds)
    }
    LibraryPanel {
        anchors.fill: parent
        all: Library.transitions
        hint: qsTr("Search transitions")
        card: LibraryCard {
            property var entry: ({})
            text: entry.name ?? ""; about: entry.about ?? ""
            on: root.there > 0 && entry.kind === root.there
            thing: ({ kind: "transition", blend: entry.kind, ends: entry.ends ?? false, seconds: root.seconds })
            onChosen: root.use(entry)
            onCarried: (thing, x, y) => root.carried(thing, x, y)
            onDropped: put => root.dropped(put)
            TransitionPicture { anchors.fill: parent; kind: parent.parent.entry?.kind ?? 1; playing: parent.parent.hovered }
        }
        footer: [
            Label {
                Layout.fillWidth: true
                visible: root.height > 320 || root.note !== ""
                wrapMode: Text.Wrap; font.pixelSize: 12
                color: root.note ? Theme.warning : Theme.quiet
                text: root.note || (root.there > 0 ? qsTr("At the nearest cut: %1").arg(Library.transition(root.there)?.name ?? "") : qsTr("Click one for the cut nearest the playhead, or drag it onto a cut."))
            },
            LabelledSlider {
                Layout.fillWidth: true
                label: qsTr("Length"); unit: qsTr(" s"); decimals: 1; from: 0.2; to: 4
                value: root.there > 0 ? root.timeline.library.secondsAt(root.cut) : root.seconds
                onMoved: v => { root.seconds = Math.round(v * 10) / 10; if (root.there > 0) root.timeline.library.putTransition(root.cut, root.there, root.seconds) }
            },
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                PushButton { text: qsTr("Every cut"); enabled: root.there > 0 && project.sectionCount > 2; onClicked: project.setAllEntrances(root.there, root.timeline.library.secondsAt(root.cut)); Layout.fillWidth: true; ToolTip.text: qsTr("Give every cut this transition"); ToolTip.visible: hovered; ToolTip.delay: 500 }
                PushButton { text: qsTr("Remove"); enabled: root.there > 0; onClicked: root.timeline.library.putTransition(root.cut, 0, 1); Layout.fillWidth: true; ToolTip.text: qsTr("Take the transition off the nearest cut"); ToolTip.visible: hovered; ToolTip.delay: 500 }
            }
        ]
    }
}
