import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import E360
import "."

ApplicationWindow {
    id: window
    width: 1360; height: 820
    minimumWidth: 900; minimumHeight: 560
    visible: true
    color: Theme.window
    title: player.loaded ? (project.name || player.title) + (project.dirty ? " *" : "") : qsTr("Open a clip to start")
    palette.windowText: Theme.text
    palette.buttonText: Theme.text
    palette.button: Theme.raised
    palette.mid: Theme.line
    palette.window: Theme.panel
    palette.base: Theme.window
    palette.text: Theme.text
    palette.placeholderText: Theme.quiet

    function showHelp() { helpWindow.open(player.loaded ? (project.following || tracker.picking || tracker.running ? "09-track" : project.keyCount > 0 ? "07-keyframes" : player.is360 ? "02-look-around" : "03-playback") : "01-start") }

    ProjectDialogs { id: files }
    property bool leaving: false
    onClosing: close => {
        if (exporter.running) { close.accepted = false; exportDialog.askToStop(); return }
        if (leaving || !project.dirty) return
        close.accepted = false
        files.ifSafe(() => { leaving = true; Qt.quit() })
    }
    HelpWindow { id: helpWindow; palette: window.palette }
    ExportDialog { id: exportDialog; onHelpWanted: helpWindow.open("06-export") }

    Shortcut { sequence: StandardKey.Open; onActivated: files.open() }
    Shortcut { sequence: "Ctrl+E"; enabled: player.loaded; onActivated: exportDialog.open() }
    Shortcut { sequence: "F1"; onActivated: window.showHelp() }
    Shortcut { sequence: "Space"; onActivated: project.togglePlay() }
    Shortcut { sequence: "Left"; onActivated: player.step(-1) }
    Shortcut { sequence: "Right"; onActivated: player.step(1) }
    Shortcut { sequence: "Home"; onActivated: player.seek(0) }
    Shortcut { sequence: "End"; onActivated: player.seek(player.duration) }
    Shortcut { sequence: "R"; onActivated: project.resetView() }
    Shortcut { sequence: "T"; enabled: tracker.ready && !tracker.running; onActivated: tracker.picking = !tracker.picking }
    Shortcut { sequence: "Escape"; enabled: tracker.picking || tracker.running; onActivated: tracker.running ? tracker.stop() : tracker.picking = false }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            color: Theme.panel
            Layout.fillWidth: true
            implicitHeight: 52
            RowLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: Theme.gap
                Button { text: qsTr("Open"); onClicked: files.open() }
                Button { text: qsTr("Save"); enabled: project.canSave && (project.dirty || !project.hasFile); opacity: enabled ? 1 : 0.4; onClicked: files.save() }
                Button { text: qsTr("Undo"); enabled: project.canUndo; opacity: enabled ? 1 : 0.4; onClicked: project.undo() }
                Button { text: qsTr("Redo"); enabled: project.canRedo; opacity: enabled ? 1 : 0.4; onClicked: project.redo() }
                Label { text: player.loaded ? player.title : ""; color: Theme.text; font.bold: true; elide: Text.ElideMiddle; Layout.maximumWidth: 420 }
                Label { text: player.summary; color: Theme.quiet; elide: Text.ElideRight; Layout.fillWidth: true }
                Button { text: qsTr("Export"); enabled: player.loaded; onClicked: exportDialog.open() }
                Button { text: qsTr("Help"); onClicked: window.showHelp() }
            }
        }
        RowLayout {
            spacing: 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                SphereView {
                    id: sphere
                    // Takes the shape of the finished picture.
                    anchors.centerIn: parent
                    width: player.is360 ? Math.min(parent.width, parent.height * project.aspect) : parent.width
                    height: player.is360 ? width / project.aspect : parent.height
                    Component.onCompleted: player.view = sphere
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: player.is360
                    cursorShape: !enabled ? Qt.ArrowCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property point last
                    onPressed: mouse => last = Qt.point(mouse.x, mouse.y)
                    onPositionChanged: mouse => { sphere.drag(mouse.x - last.x, mouse.y - last.y); last = Qt.point(mouse.x, mouse.y) }
                    onWheel: wheel => sphere.fov *= Math.pow(0.999, wheel.angleDelta.y)
                    onDoubleClicked: project.resetView()
                }
                TrackOverlay { view: sphere; anchors.fill: sphere }
                DropArea {
                    anchors.fill: parent
                    onDropped: drop => { if (drop.hasUrls) files.openFile(drop.urls[0]) }
                }
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 48, 460)
                    spacing: Theme.gap
                    visible: !player.loaded
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: player.error ? Theme.warning : Theme.text
                        font.pixelSize: player.error ? 16 : 20
                        text: player.loading ? qsTr("Opening…") : player.error ? player.error : qsTr("Drop a clip here")
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !player.loading && !player.error
                        horizontalAlignment: Text.AlignHCenter
                        color: Theme.quiet
                        text: qsTr("360 clips (.osv) and ordinary video (.mp4, .mov)")
                    }
                }
            }
            ViewPanel { view: sphere; Layout.preferredWidth: 280; Layout.fillHeight: true; visible: player.loaded }
        }
        KeyframeStrip { Layout.fillWidth: true; visible: player.loaded }
        Transport { Layout.fillWidth: true }
    }
}
