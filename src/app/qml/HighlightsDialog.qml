import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Finds the best moments of the clips, and puts the ones the person keeps on the timeline.
Dialog {
    id: root
    signal helpWanted()
    readonly property var chosen: highlights.settings
    readonly property var moments: visible ? highlights.moments : []  // not worked out for nothing

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 40, 760)
    height: Math.min(parent.height - 40, 620)
    modal: true
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }

    component Choice: Tick { property string name; checked: root.chosen[name]; onToggled: highlights.set(name, checked); Layout.fillWidth: true }
    function clock(s) { return Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0") }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        Label { text: qsTr("Find highlights"); color: Theme.text; font { pixelSize: 17; bold: true } }
        Label {
            text: qsTr("Looks and listens through your clips and picks the best moments. You choose which of them go on the timeline.")
            color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true
        }
        RowLayout {
            spacing: 24
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                Layout.preferredWidth: 230
                Layout.fillWidth: false
                Layout.fillHeight: true
                Layout.alignment: Qt.AlignTop
                spacing: 0
                Label { text: qsTr("What counts"); color: Theme.quiet }
                Choice { name: "bends"; text: qsTr("Bends") }
                Choice { name: "company"; text: qsTr("Riders, people and animals") }
                Choice { name: "speech"; text: qsTr("When someone speaks") }
                Choice { name: "sound"; text: qsTr("Sudden sounds") }
                Choice { name: "scenery"; text: qsTr("New scenery") }
                LabelledSlider { label: qsTr("All together about"); unit: qsTr(" s"); from: 10; to: 300; value: root.chosen.together; onMoved: v => highlights.set("together", Math.round(v / 5) * 5); Layout.fillWidth: true; Layout.topMargin: 10 }
                LabelledSlider { label: qsTr("Each about"); unit: qsTr(" s"); from: 2; to: 20; value: root.chosen.each; onMoved: v => highlights.set("each", Math.round(v)); Layout.fillWidth: true; Layout.topMargin: 6 }
                Choice { name: "turn"; text: qsTr("Turn the view to them"); Layout.topMargin: 10 }
                Choice { visible: project.mediaCount > 1; name: "all"; enabled: !highlights.running; text: qsTr("Look through all %1 clips").arg(project.mediaCount) }
                Item { Layout.fillHeight: true }
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Rectangle { anchors.fill: parent; color: Theme.window; radius: 6 }
                ColumnLayout {
                    visible: root.moments.length === 0 || highlights.running
                    anchors.centerIn: parent
                    width: parent.width - 60
                    spacing: 10
                    Label {
                        text: highlights.running ? qsTr("Looking and listening…") : highlights.message || (highlights.looked ? "" : qsTr("The moments show here. A long clip takes a few minutes, but only the first time."))
                        color: highlights.failed && !highlights.running ? Theme.warning : Theme.quiet
                        wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; Layout.fillWidth: true
                    }
                    ProgressBar { visible: highlights.running; Layout.fillWidth: true; value: highlights.progress; indeterminate: highlights.progress <= 0; palette.dark: Theme.accent; Accessible.name: qsTr("Progress of looking") }
                    Label {
                        visible: highlights.running && highlights.secondsLeft >= 0
                        text: highlights.secondsLeft < 90 ? qsTr("About %1 s left").arg(Math.ceil(highlights.secondsLeft)) : qsTr("About %1 min left").arg(Math.round(highlights.secondsLeft / 60))
                        color: Theme.quiet; horizontalAlignment: Text.AlignHCenter; Layout.fillWidth: true
                    }
                    Label { visible: highlights.running && highlights.onProcessor; text: qsTr("The graphics card could not be used, so this is slow."); color: Theme.quiet; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; Layout.fillWidth: true }
                }
                ListView {
                    id: list
                    visible: root.moments.length > 0 && !highlights.running
                    anchors { fill: parent; margins: 8 }
                    clip: true
                    spacing: 4
                    model: root.visible ? highlights.count : 0
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { id: bar }
                    delegate: Rectangle {
                        id: card
                        required property int index
                        readonly property var moment: root.moments[index] ?? ({ on: false, start: 0, end: 0, why: "", name: "", picture: "" })
                        property string label: qsTr("Highlight %1").arg(index + 1)
                        width: list.width - (bar.visible && bar.size < 1 ? 12 : 0); height: 60
                        radius: 6
                        color: hover.hovered ? Theme.raised : Theme.panel
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: label + ": " + moment.why
                        Accessible.checked: moment.on
                        HoverHandler { id: hover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: highlights.toggle(card.index) }
                        RowLayout {
                            anchors { fill: parent; leftMargin: 10; rightMargin: 6 }
                            spacing: 10
                            Tick { checked: card.moment.on; onToggled: { highlights.toggle(card.index); checked = Qt.binding(() => card.moment.on) } }
                            Rectangle {
                                implicitWidth: 85; implicitHeight: 48; radius: 3; color: "black"; clip: true
                                opacity: card.moment.on ? 1 : 0.4
                                Image { anchors.fill: parent; source: card.moment.picture ?? ""; fillMode: Image.PreserveAspectCrop }
                            }
                            ColumnLayout {
                                spacing: 3
                                opacity: card.moment.on ? 1 : 0.5
                                Label { text: card.moment.why; color: Theme.text; elide: Text.ElideRight; Layout.fillWidth: true }
                                Label {
                                    text: qsTr("%1 to %2").arg(root.clock(card.moment.start)).arg(root.clock(card.moment.end)) + (project.mediaCount > 1 ? " · " + card.moment.name : "")
                                    color: Theme.quiet; font.pixelSize: 12; elide: Text.ElideMiddle; Layout.fillWidth: true
                                }
                            }
                            // Closing takes this row away, and its names with it.
                            IconButton { symbol: "play"; tip: qsTr("Watch this moment in its clip"); onClicked: { const i = card.index, found = highlights; root.close(); found.show(i) } }
                        }
                    }
                }
            }
        }
        Label { visible: highlights.failed && !highlights.running && root.moments.length > 0; text: highlights.message; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            Label {
                visible: root.moments.length > 0 && !highlights.running
                text: qsTr("%1 of %2 chosen, %3 s together").arg(highlights.chosen).arg(root.moments.length).arg(Math.round(highlights.seconds)); color: Theme.quiet
            }
            Item { Layout.fillWidth: true }
            PushButton { text: qsTr("Close"); onClicked: root.close() }
            PushButton { visible: highlights.running; text: qsTr("Stop looking"); onClicked: highlights.stop() }
            PushButton { visible: !highlights.running && !highlights.looked; enabled: highlights.ready; highlighted: root.moments.length === 0; text: root.moments.length > 0 ? qsTr("Look through the rest") : qsTr("Find the best moments"); onClicked: highlights.find() }
            PushButton { visible: !highlights.running && root.moments.length > 0; enabled: highlights.chosen > 0; highlighted: true; text: qsTr("Put them on the timeline"); onClicked: { root.close(); highlights.add() } }
        }
    }
}
