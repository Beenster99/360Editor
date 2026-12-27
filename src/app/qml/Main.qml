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
    title: named ? named + (project.dirty ? " *" : "") : qsTr("Open a clip to start")
    readonly property string named: project.name || (project.mediaCount > 1 ? qsTr("New project") : player.loaded ? player.title : "")
    palette {
        window: Theme.panel; windowText: Theme.text
        base: Theme.window; text: Theme.text; placeholderText: Theme.quiet
        button: Theme.raised; buttonText: Theme.text
        light: Theme.line; midlight: Theme.line; mid: Theme.line; dark: Theme.accent
        highlight: Theme.accent; highlightedText: Theme.text; brightText: "white"
        toolTipBase: Theme.raised; toolTipText: Theme.text
    }

    function showHelp(page) { helpWindow.open(page || (!player.loaded ? "01-start" : project.previewing ? "12-timeline" : inspector.titled ? "13-titles" : inspector.musical ? "14-sound" : inspector.chosen === "view" && project.keyCount > 0 ? "07-keyframes" : inspector.tab.help)) }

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

    Shortcut { sequence: "Escape"; enabled: tracker.picking || tracker.running; onActivated: tracker.running ? tracker.stop() : tracker.picking = false }

    DropArea {
        anchors.fill: parent
        onDropped: drop => { if (drop.hasUrls) files.drop(drop.urls) }
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            color: Theme.panel
            Layout.fillWidth: true
            implicitHeight: 46
            EditorMenu {
                id: menu
                anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter }
                onOpenWanted: files.open()
                onImportWanted: files.importClips()
                onSaveWanted: files.save()
                onSaveAsWanted: files.saveAs()
                onExportWanted: exportDialog.open()
                onMusicWanted: files.addMusic()
                onChangeWanted: timeline.editNearestCut()
                onMoveWanted: timeline.editMove(project.moveKey)
                onHelpWanted: page => window.showHelp(page)
                onQuitWanted: window.close()
            }
            Label {
                anchors.centerIn: parent
                width: Math.min(implicitWidth, parent.width - 2 * Math.max(menu.width, actions.width) - 40)
                elide: Text.ElideMiddle
                text: window.named + (window.named && project.dirty ? qsTr(" (not saved)") : "")
                color: Theme.quiet
                font.pixelSize: 13
            }
            RowLayout {
                id: actions
                anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                spacing: 6
                IconButton { symbol: "open"; text: qsTr("Open"); tip: qsTr("Open clips or a project"); onClicked: files.open() }
                IconButton { symbol: "save"; text: qsTr("Save"); tip: qsTr("Save your edit as a project"); enabled: project.canSave && (project.dirty || !project.hasFile); onClicked: files.save() }
                IconButton { symbol: "export"; text: qsTr("Export"); tip: qsTr("Make the finished video"); strong: true; enabled: project.sectionCount > 0; onClicked: exportDialog.open() }
            }
        }
        SplitView {
            orientation: Qt.Vertical
            Layout.fillWidth: true
            Layout.fillHeight: true
            handle: Item {
                implicitHeight: 6
                Rectangle { anchors.centerIn: parent; width: 40; height: 2; radius: 1; color: parent.SplitHandle.hovered || parent.SplitHandle.pressed ? Theme.accent : Theme.line }
            }
            RowLayout {
                spacing: 0
                SplitView.fillHeight: true
                SplitView.minimumHeight: 260
                MediaPanel { id: media; roomy: window.width >= 1180; visible: project.mediaCount > 0; Layout.fillHeight: true; onImportWanted: files.importClips() }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    PreviewBar { visible: project.previewing; Layout.fillWidth: true }
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        SphereView {
                            id: sphere
                            // Takes the shape of the finished picture.
                            visible: player.loaded
                            anchors.centerIn: parent
                            width: Math.min(parent.width, parent.height * project.aspect)
                            height: width / project.aspect
                            Component.onCompleted: player.view = sphere
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: player.is360
                            cursorShape: !enabled ? Qt.ArrowCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            property point last
                            onPressed: mouse => { sphere.forceActiveFocus(); last = Qt.point(mouse.x, mouse.y) }
                            onPositionChanged: mouse => { sphere.drag(mouse.x - last.x, mouse.y - last.y); last = Qt.point(mouse.x, mouse.y) }
                            onWheel: wheel => sphere.fov *= Math.pow(0.999, wheel.angleDelta.y)
                            onDoubleClicked: project.resetView()
                        }
                        TitleOverlay { anchors.fill: sphere }
                        TrackOverlay { view: sphere; anchors.fill: sphere }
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
                                text: player.loading ? qsTr("Opening…") : player.error ? player.error : qsTr("Drop your clips here")
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: !player.loading && !player.error
                                horizontalAlignment: Text.AlignHCenter
                                color: Theme.quiet
                                text: qsTr("360 clips (.osv) and ordinary video (.mp4, .mov)")
                            }
                            PushButton { visible: !player.loading; highlighted: true; text: qsTr("Open a clip"); onClicked: files.open(); Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 8 }
                        }
                    }
                    Transport { Layout.fillWidth: true }
                }
                Inspector { id: inspector; onMusicWanted: files.addMusic(); view: sphere; Layout.leftMargin: 6; Layout.preferredWidth: 320; Layout.fillHeight: true; visible: player.loaded }
            }
            Timeline { id: timeline; onMusicWanted: files.addMusic(); SplitView.preferredHeight: wantedHeight; SplitView.minimumHeight: 140 }
        }
    }
}
