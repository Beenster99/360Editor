import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// What is being exported, what waits and what is done. The window can be closed meanwhile: the queue goes on.
Dialog {
    id: root
    signal helpWanted()
    signal quitWanted()
    readonly property bool busy: exporter.running || exporter.waiting > 0
    readonly property int over: exporter.queue.filter(j => j.state !== "waiting" && j.state !== "running").length
    property bool leaving: false

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 40, 620)
    height: Math.min(parent.height - 40, implicitHeight)
    modal: true
    padding: 20
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }

    function leftText(s) {
        if (s < 0) return qsTr("Working out how long this will take…")
        if (s < 60) return qsTr("Less than a minute left")
        return s < 5400 ? qsTr("About %1 min left").arg(Math.round(s / 60)) : qsTr("About %1 hours left").arg((s / 3600).toFixed(1))
    }
    // Asked when the whole window is closed, which throws away what isn't finished.
    function askToLeave() { question.open() }

    Dialog {
        id: question
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 440
        modal: true
        padding: 20
        background: Rectangle { color: Theme.raised; border.color: Theme.line; radius: 6 }
        contentItem: ColumnLayout {
            spacing: Theme.gap
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.text
                text: exporter.running ? qsTr("An export is still running. Closing the program stops it, deletes the unfinished file and empties the queue.")
                                       : qsTr("The export queue has videos that are not made yet. Closing the program empties it.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                PushButton { text: qsTr("Close the program"); onClicked: { question.close(); root.leaving = true; exporter.giveUp(); if (!exporter.running) root.quitWanted() } }
                PushButton { text: qsTr("Stay"); highlighted: true; onClicked: question.close() }
            }
        }
    }
    Connections {
        target: exporter
        function onRunningChanged() {
            if (exporter.running) return
            if (root.leaving) { root.leaving = false; root.quitWanted() }
            else if (!root.busy) question.close()
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        RowLayout {
            Label { text: qsTr("Export queue"); color: Theme.text; font { pixelSize: 18; bold: true } Layout.fillWidth: true }
            PushButton { visible: root.over > 0; text: qsTr("Clear finished"); onClicked: exporter.clearFinished() }
        }
        Label {
            visible: exporter.queue.length === 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.quiet
            text: qsTr("Nothing here yet. Choose Export, then Add to queue, to line up several videos and make them one after the other.")
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: contentHeight
            clip: true
            spacing: 6
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { id: bar }
            model: exporter.queue.length
            delegate: Rectangle {
                id: card
                required property int index
                readonly property var job: exporter.queue[index] ?? ({ name: "", detail: "", state: "", problem: "", file: "" })
                readonly property bool runs: job.state === "running"
                width: list.width - (bar.visible && bar.size < 1 ? 12 : 0)
                height: words.implicitHeight + 20
                radius: 6
                color: Theme.window
                border { width: runs ? 1 : 0; color: Theme.accent }
                ColumnLayout {
                    id: words
                    anchors { left: parent.left; right: buttons.left; top: parent.top; margins: 10 }
                    spacing: 4
                    Label { text: card.job.name; color: Theme.text; elide: Text.ElideMiddle; Layout.fillWidth: true }
                    Label { text: card.job.detail; color: Theme.quiet; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                    ProgressBar { visible: card.runs; value: exporter.progress; palette.dark: Theme.accent; palette.midlight: Theme.line; Layout.fillWidth: true }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: card.job.state === "failed" ? Theme.warning : card.runs ? Theme.text : Theme.quiet
                        text: card.runs ? Math.floor(exporter.progress * 100) + "% · " + root.leftText(exporter.secondsLeft)
                            : card.job.state === "waiting" ? qsTr("Waiting") : card.job.state === "done" ? qsTr("Finished")
                            : card.job.state === "stopped" ? qsTr("Stopped. The unfinished file was deleted.") : card.job.problem
                    }
                    Label { visible: card.runs && exporter.encoder !== ""; text: qsTr("Encoding with: %1").arg(exporter.encoder); color: Theme.quiet; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                    Label { visible: card.job.state === "done" && card.job.problem !== ""; text: card.job.problem; color: Theme.warning; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                }
                RowLayout {
                    id: buttons
                    anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    PushButton { visible: card.job.state === "done"; text: qsTr("Open folder"); onClicked: Qt.openUrlExternally(card.job.file.toString().replace(/\/[^\/]*$/, "")) }
                    PushButton { visible: card.job.state === "failed" || card.job.state === "stopped"; text: qsTr("Try again"); onClicked: { exporter.again(card.index); exporter.start() } }
                    IconButton {
                        symbol: "clear"; symbolSize: 16
                        tip: card.runs ? qsTr("Stop this one and go on with the next") : card.job.state === "waiting" ? qsTr("Take it out of the queue") : qsTr("Take it off the list")
                        onClicked: exporter.remove(card.index)
                    }
                }
            }
        }
        Label {
            visible: exporter.running
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.quiet
            text: qsTr("You can close this and go on editing. Changes you make now don't affect what is in the queue.")
        }
        RowLayout {
            spacing: 8
            Layout.alignment: Qt.AlignRight
            PushButton {
                visible: exporter.running
                text: qsTr("Stop")
                ToolTip { text: qsTr("Deletes the unfinished file. The others stay in the queue"); visible: parent.hovered; delay: 500 }
                onClicked: exporter.cancel()
            }
            PushButton { text: qsTr("Close"); onClicked: root.close() }
            PushButton { visible: !exporter.running && exporter.waiting > 0; text: qsTr("Start"); highlighted: true; onClicked: exporter.start() }
        }
    }
}
