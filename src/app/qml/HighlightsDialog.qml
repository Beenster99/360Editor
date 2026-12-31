import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import E360
import "."

// Finds the best moments of the clips. The person watches them here, and puts the ones they choose on the timeline.
Dialog {
    id: root
    signal helpWanted()
    readonly property var taste: highlights.settings
    readonly property var moments: visible ? highlights.moments : []  // not worked out for nothing
    readonly property var watched: moments[momentViewer.index] ?? null
    readonly property bool found: moments.length > 0 && !highlights.running
    property bool choosing: false  // what counts, in place of the list

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 24, 1320)
    height: Math.min(parent.height - 24, 860)
    modal: true
    padding: 16
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    onAboutToShow: { player.pause(); choosing = false }
    onOpened: showOne()
    onClosed: momentViewer.close()
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }
    Connections { target: highlights; enabled: root.opened; function onChanged() { Qt.callLater(root.showOne) } }

    // There is always one to see, once there are any. It waits for Play.
    function showOne() {
        if (!opened) return
        if (highlights.running) { if (momentViewer.index >= 0) momentViewer.close() }
        else if (momentViewer.index < 0 && highlights.count > 0) { momentViewer.watch(0, false); list.forceActiveFocus() }
    }
    function watch(index) {
        if (index < 0 || index >= highlights.count) return
        momentViewer.watch(index)
        list.positionViewAtIndex(index, ListView.Contain)
        list.forceActiveFocus()
    }
    function clock(s) { return Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0") }

    component Choice: Tick { property string name; checked: root.taste[name]; onToggled: highlights.set(name, checked); Layout.fillWidth: true }
    component Page: PushButton {
        property bool current
        highlighted: current
        Accessible.checked: current
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label { text: qsTr("Find highlights"); color: Theme.text; font { pixelSize: 17; bold: true } }
            Label {
                text: root.found ? qsTr("Watch them, and tick the ones you want on the timeline") : qsTr("Looks and listens through your clips and picks the best moments")
                color: Theme.quiet; elide: Text.ElideRight; Layout.fillWidth: true; Layout.leftMargin: 8
            }
        }
        RowLayout {
            spacing: 16
            Layout.fillWidth: true
            Layout.fillHeight: true

            // The one being watched.
            ColumnLayout {
                spacing: 8
                Layout.fillWidth: true
                Layout.fillHeight: true
                Item {
                    id: space
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Rectangle { anchors.fill: parent; color: Theme.window; radius: 6 }
                    SphereView {
                        id: sphere
                        visible: root.found
                        anchors.centerIn: parent
                        width: Math.min(parent.width, parent.height * project.aspect)
                        height: width / project.aspect
                        Component.onCompleted: momentViewer.view = sphere
                    }
                    MouseArea { anchors.fill: sphere; enabled: root.found; cursorShape: Qt.PointingHandCursor; onClicked: { momentViewer.toggle(); list.forceActiveFocus() } }
                    BusyIndicator { anchors.centerIn: parent; running: momentViewer.loading; visible: running }
                    Label {
                        visible: root.found && momentViewer.problem !== ""
                        anchors.centerIn: parent
                        width: parent.width - 60
                        text: momentViewer.problem
                        color: Theme.warning; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                    }
                    ColumnLayout {
                        visible: !root.found
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 60, 420)
                        spacing: 10
                        Label {
                            text: highlights.running ? qsTr("Looking and listening…") : highlights.message || (highlights.looked ? "" : qsTr("You watch the moments here. A long clip takes a few minutes, but only the first time."))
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
                }
                RowLayout {
                    visible: root.found
                    spacing: 6
                    Layout.fillWidth: true
                    IconButton { focusPolicy: Qt.TabFocus; symbol: "previous"; tip: qsTr("The highlight before"); enabled: momentViewer.index > 0; onClicked: root.watch(momentViewer.index - 1) }
                    IconButton {
                        focusPolicy: Qt.TabFocus
                        symbol: momentViewer.playing ? "pause" : "play"
                        tip: momentViewer.playing ? qsTr("Pause this highlight") : qsTr("Play this highlight")
                        strong: true
                        symbolSize: 22
                        enabled: momentViewer.index >= 0
                        onClicked: momentViewer.toggle()
                        Layout.preferredWidth: 52; Layout.preferredHeight: 38
                    }
                    IconButton { focusPolicy: Qt.TabFocus; symbol: "next"; tip: qsTr("The next highlight"); enabled: momentViewer.index + 1 < root.moments.length; onClicked: root.watch(momentViewer.index + 1) }
                    SlimSlider {
                        property string label: qsTr("Place in the highlight")
                        Accessible.name: label
                        focusPolicy: Qt.TabFocus
                        enabled: momentViewer.index >= 0
                        to: Math.max(0.1, momentViewer.length)
                        value: momentViewer.now
                        onMoved: momentViewer.goTo(value, true)
                        onPressedChanged: if (!pressed) { momentViewer.goTo(value); value = Qt.binding(() => momentViewer.now) }
                        Layout.fillWidth: true
                    }
                    Label { text: root.clock(momentViewer.now) + " / " + root.clock(momentViewer.length); color: Theme.quiet; font.features: { "tnum": 1 } }
                    IconButton {
                        property real before: 1
                        focusPolicy: Qt.TabFocus
                        symbol: player.volume > 0 ? "volume" : "muted"
                        tip: player.volume > 0 ? qsTr("Turn the sound off") : qsTr("Turn the sound on")
                        onClicked: if (player.volume > 0) { before = player.volume; player.volume = 0 } else player.volume = before
                    }
                }
                RowLayout {
                    visible: root.found
                    spacing: 10
                    Layout.fillWidth: true
                    Tick {
                        focusPolicy: Qt.TabFocus
                        text: qsTr("Add this one to the timeline")
                        enabled: root.watched !== null
                        checked: root.watched?.on ?? false
                        onToggled: { highlights.toggle(momentViewer.index); checked = Qt.binding(() => root.watched?.on ?? false) }
                    }
                    Label {
                        text: root.watched ? root.watched.why + " · " + root.watched.name : ""
                        color: Theme.quiet; elide: Text.ElideMiddle; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true
                    }
                    // Closing takes the names in here away.
                    IconButton { focusPolicy: Qt.TabFocus; symbol: "clip"; text: qsTr("Open in its clip"); tip: qsTr("Close this and mark the moment in its clip, to change where it starts and ends"); enabled: root.watched !== null; onClicked: { const i = momentViewer.index, all = highlights; root.close(); all.show(i) } }
                }
            }

            // All of them, or what counts.
            ColumnLayout {
                spacing: 8
                Layout.preferredWidth: 310
                Layout.maximumWidth: 310
                Layout.fillHeight: true
                RowLayout {
                    visible: root.found
                    spacing: 6
                    Page { text: qsTr("Highlights (%1)").arg(root.moments.length); current: !root.choosing; onClicked: root.choosing = false }
                    Page { text: qsTr("What counts"); current: root.choosing; onClicked: root.choosing = true }
                }
                ScrollView {
                    id: side
                    visible: !root.found || root.choosing
                    enabled: !highlights.running
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ColumnLayout {
                        width: side.availableWidth - 12
                        spacing: 0
                        Label { visible: !root.found; text: qsTr("What counts"); color: Theme.quiet }
                        Choice { name: "bends"; text: qsTr("Bends") }
                        Choice { name: "company"; text: qsTr("Riders, people and animals") }
                        Choice { name: "speech"; text: qsTr("When someone speaks") }
                        Choice { name: "sound"; text: qsTr("Sudden sounds") }
                        Choice { name: "scenery"; text: qsTr("New scenery") }
                        LabelledSlider { label: qsTr("All together about"); unit: qsTr(" s"); from: 10; to: 300; value: root.taste.together; onMoved: v => highlights.set("together", Math.round(v / 5) * 5); Layout.fillWidth: true; Layout.topMargin: 10 }
                        LabelledSlider { label: qsTr("Each about"); unit: qsTr(" s"); from: 2; to: 20; value: root.taste.each; onMoved: v => highlights.set("each", Math.round(v)); Layout.fillWidth: true; Layout.topMargin: 6 }
                        Choice { name: "turn"; text: qsTr("Turn the view to them"); Layout.topMargin: 10 }
                        Choice { visible: project.mediaCount > 1; name: "all"; text: qsTr("Look through all %1 clips").arg(project.mediaCount) }
                    }
                }
                Rectangle {
                    visible: root.found && !root.choosing
                    color: Theme.window
                    radius: 6
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ListView {
                        id: list
                        anchors { fill: parent; margins: 6 }
                        clip: true
                        spacing: 4
                        model: root.visible ? highlights.count : 0
                        boundsBehavior: Flickable.StopAtBounds
                        keyNavigationEnabled: false
                        ScrollBar.vertical: ScrollBar { id: bar }
                        Keys.onSpacePressed: momentViewer.toggle()
                        Keys.onReturnPressed: highlights.toggle(momentViewer.index)
                        Keys.onEnterPressed: highlights.toggle(momentViewer.index)
                        Keys.onUpPressed: root.watch(momentViewer.index - 1)
                        Keys.onDownPressed: root.watch(momentViewer.index + 1)
                        delegate: Rectangle {
                            id: card
                            required property int index
                            readonly property var moment: root.moments[index] ?? ({ on: false, used: false, start: 0, end: 0, why: "", name: "", picture: "" })
                            readonly property bool current: momentViewer.index === index
                            property string label: qsTr("Highlight %1").arg(index + 1)
                            width: list.width - (bar.visible && bar.size < 1 ? 12 : 0); height: 60
                            radius: 6
                            color: hover.hovered || current ? Theme.raised : Theme.panel
                            border { width: current ? 2 : 0; color: Theme.accent }
                            Accessible.role: Accessible.ListItem
                            Accessible.name: label + ": " + moment.why
                            HoverHandler { id: hover }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.watch(card.index) }
                            RowLayout {
                                anchors { fill: parent; leftMargin: 10; rightMargin: 8 }
                                spacing: 10
                                Tick {
                                    property string label: qsTr("Choose highlight %1").arg(card.index + 1)
                                    Accessible.name: label
                                    focusPolicy: Qt.TabFocus
                                    checked: card.moment.on
                                    onToggled: { highlights.toggle(card.index); checked = Qt.binding(() => card.moment.on) }
                                }
                                Rectangle {
                                    implicitWidth: 85; implicitHeight: 48; radius: 3; color: "black"; clip: true
                                    Image { anchors.fill: parent; source: card.moment.picture ?? ""; fillMode: Image.PreserveAspectCrop }
                                }
                                ColumnLayout {
                                    spacing: 3
                                    Label { text: card.moment.why; color: Theme.text; elide: Text.ElideRight; Layout.fillWidth: true }
                                    Label {
                                        text: card.moment.used ? qsTr("On the timeline") : qsTr("%1 to %2").arg(root.clock(card.moment.start)).arg(root.clock(card.moment.end))
                                        color: Theme.quiet; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true
                                    }
                                }
                            }
                        }
                    }
                }
                RowLayout {
                    visible: root.found && !root.choosing
                    spacing: 6
                    Page { text: qsTr("Tick all"); enabled: highlights.chosen < root.moments.length; onClicked: highlights.chooseAll(true) }
                    Page { text: qsTr("Tick none"); enabled: highlights.chosen > 0; onClicked: highlights.chooseAll(false) }
                }
            }
        }
        Label { visible: highlights.failed && root.found; text: highlights.message; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            Label {
                visible: root.found
                text: highlights.chosen > 0 ? qsTr("%1 of %2 chosen, %3 s together").arg(highlights.chosen).arg(root.moments.length).arg(Math.round(highlights.seconds)) : qsTr("None chosen yet")
                color: Theme.quiet; elide: Text.ElideRight; Layout.fillWidth: true
            }
            Item { visible: !root.found; Layout.fillWidth: true }
            PushButton { text: qsTr("Close"); onClicked: root.close() }
            PushButton { visible: highlights.running; text: qsTr("Stop looking"); onClicked: highlights.stop() }
            PushButton { visible: !highlights.running && !highlights.looked; enabled: highlights.ready; highlighted: !root.found; text: root.found ? qsTr("Look through the rest") : qsTr("Find the best moments"); onClicked: highlights.find() }
            PushButton { visible: root.found; enabled: highlights.chosen > 0; highlighted: true; text: qsTr("Put them on the timeline"); onClicked: { root.close(); highlights.add() } }
        }
    }
}
