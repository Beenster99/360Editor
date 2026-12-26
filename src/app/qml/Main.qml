import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import E360
import "."

ApplicationWindow {
    id: window
    width: 1360; height: 820
    minimumWidth: 900; minimumHeight: 560
    visible: true
    color: Theme.window
    title: player.loaded ? player.title : qsTr("Open a clip to start")
    palette.windowText: Theme.text
    palette.buttonText: Theme.text
    palette.button: Theme.raised
    palette.mid: Theme.line
    palette.window: Theme.panel
    palette.base: Theme.window
    palette.text: Theme.text
    palette.placeholderText: Theme.quiet

    function showHelp() { helpWindow.open(player.loaded ? (player.is360 ? "02-look-around" : "03-playback") : "01-start") }

    FileDialog {
        id: picker
        title: qsTr("Open a clip")
        nameFilters: [qsTr("Video (*.osv *.lrf *.mp4 *.mov *.m4v *.mkv *.OSV *.LRF *.MP4 *.MOV)"), qsTr("All files (*)")]
        onAccepted: player.open(selectedFile)
    }
    HelpWindow { id: helpWindow; palette: window.palette }

    Shortcut { sequence: StandardKey.Open; onActivated: picker.open() }
    Shortcut { sequence: "F1"; onActivated: window.showHelp() }
    Shortcut { sequence: "Space"; onActivated: player.toggle() }
    Shortcut { sequence: "Left"; onActivated: player.step(-1) }
    Shortcut { sequence: "Right"; onActivated: player.step(1) }
    Shortcut { sequence: "Home"; onActivated: player.seek(0) }
    Shortcut { sequence: "End"; onActivated: player.seek(player.duration) }
    Shortcut { sequence: "R"; onActivated: sphere.resetView() }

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
                Button { text: qsTr("Open clip"); onClicked: picker.open() }
                Label { text: player.loaded ? player.title : ""; color: Theme.text; font.bold: true; elide: Text.ElideMiddle; Layout.maximumWidth: 420 }
                Label { text: player.summary; color: Theme.quiet; elide: Text.ElideRight; Layout.fillWidth: true }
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
                    anchors.fill: parent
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
                    onDoubleClicked: sphere.resetView()
                }
                DropArea {
                    anchors.fill: parent
                    onDropped: drop => { if (drop.hasUrls) player.open(drop.urls[0]) }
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
        Transport { Layout.fillWidth: true }
    }
}
