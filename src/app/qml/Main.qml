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
    readonly property string named: project.name || (project.begun || project.mediaCount > 1 ? qsTr("New project") : player.loaded ? player.title : "")
    palette {
        window: Theme.panel; windowText: Theme.text
        base: Theme.window; text: Theme.text; placeholderText: Theme.quiet
        button: Theme.raised; buttonText: Theme.text
        light: Theme.line; midlight: Theme.line; mid: Theme.line; dark: Theme.accent
        highlight: Theme.accent; highlightedText: Theme.text; brightText: "white"
        toolTipBase: Theme.raised; toolTipText: Theme.text
    }

    function showHelp(page) { helpWindow.open(page || (!player.loaded ? "01-start" : project.previewing ? (player.photo ? "25-photos" : "12-timeline") : inspector.titled ? "13-titles" : inspector.musical ? "14-sound" : inspector.riding ? "25-gps" : inspector.reading ? "25-transcript" : inspector.aided ? "27-ai" : inspector.chosen === "view" && project.keyCount > 0 ? "07-keyframes" : inspector.tab.help)) }

    function showSettings(at) { desk.show("settings"); at() }

    ProjectDialogs { id: files; onHelpWanted: helpWindow.open("08-projects") }
    readonly property alias dialogs: files
    property bool leaving: false
    onClosing: close => {
        if (photos.running) { close.accepted = false; return }  // its window shows how far it is, and has Stop
        if (exporter.running || exporter.waiting > 0) { close.accepted = false; exportQueue.askToLeave(); return }
        if (leaving || !project.dirty) return
        close.accepted = false
        files.ifSafe(() => { leaving = true; Qt.quit() })
    }
    HelpWindow { id: helpWindow; palette: window.palette }
    AppSettingsDialog { id: appSettingsDialog; onHelpWanted: page => helpWindow.open(page); onReportWanted: files.saveReport() }
    EvenColorsDialog { id: evenDialog; onHelpWanted: helpWindow.open("11-colour") }
    ThumbnailDialog { id: thumbnailDialog; onHelpWanted: helpWindow.open("25-thumbnail"); onClosed: if (publishDialog.visible) thumbnail.show() }
    PublishDialog {
        id: publishDialog
        onHelpWanted: helpWindow.open("26-publish")
        onThumbnailWanted: { thumbnail.active = false; thumbnailDialog.open() }
        onTranscriptWanted: window.showSettings(() => inspector.openTranscript())
        onAiWanted: window.showSettings(() => inspector.openAi("write"))
        onChapterWanted: index => timeline.editChapter(index)
        onQueueWanted: exportQueue.open()
        onUploadWanted: uploadDialog.offer()
    }
    UploadDialog { id: uploadDialog; onHelpWanted: page => helpWindow.open(page); onStarted: publishDialog.close() }
    PhotoDialog { id: photoDialog; onHelpWanted: helpWindow.open("25-photos") }
    HighlightsDialog { id: highlightsDialog; onHelpWanted: helpWindow.open("25-highlights") }
    ExportDialog { id: exportDialog; onHelpWanted: helpWindow.open("06-export"); onQueueWanted: exportQueue.open() }
    SaveLayout { id: saveLayout; workspace: desk }
    ExportQueue { id: exportQueue; onHelpWanted: helpWindow.open("06-export#the-queue"); onQuitWanted: window.close() }

    Shortcut { sequence: "Escape"; enabled: shadow.picking; onActivated: shadow.picking = false }
    Shortcut { sequence: "Escape"; enabled: !shadow.picking && (tracker.picking || tracker.running); onActivated: tracker.running ? tracker.stop() : tracker.picking = false }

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
                workspace: desk
                onSaveLayoutWanted: saveLayout.open()
                anchors { left: parent.left; leftMargin: 6; verticalCenter: parent.verticalCenter }
                onNewWanted: files.newProject()
                onSettingsWanted: files.settings()
                onRecentWanted: file => files.openFiles([file])
                onOpenWanted: files.open()
                onImportWanted: files.importClips()
                onSaveWanted: files.save()
                onSaveAsWanted: files.saveAs()
                onExportWanted: exportDialog.open()
                onThumbnailWanted: thumbnailDialog.open()
                onPublishWanted: publishDialog.open()
                onChapterWanted: timeline.addChapter()
                onPhotosWanted: photoDialog.open()
                onHandoffWanted: exportDialog.openForEditor()
                onQueueWanted: exportQueue.open()
                onUploadsWanted: uploadDialog.look()
                onMusicWanted: files.addMusic()
                canCut: timeline.canCut
                onCutWanted: timeline.cut()
                onTranscriptWanted: window.showSettings(() => inspector.openTranscript())
                onAiWanted: page => window.showSettings(() => inspector.openAi(page))
                onAppSettingsWanted: page => appSettingsDialog.show(page)
                onChangeWanted: timeline.editNearestCut()
                onEvenColorsWanted: evenDialog.open()
                onHighlightsWanted: highlightsDialog.open()
                onMoveWanted: timeline.editMove(project.moveKey)
                objects: timeline.objects
                removal: timeline.objects.words
                onRemoveWanted: timeline.objects.removeChosen()
                onHelpWanted: page => window.showHelp(page)
                onReportWanted: files.saveReport()
                onQuitWanted: window.close()
            }
            IconButton {
                // In the middle, or as near to it as the menus and buttons allow.
                readonly property real from: menu.x + menu.width + 8
                readonly property real to: actions.x - 8
                anchors.verticalCenter: parent.verticalCenter
                x: Math.max(from, Math.min(to - width, (parent.width - width) / 2))
                visible: window.named !== "" && implicitWidth <= to - from
                text: window.named + (project.dirty ? qsTr(" (not saved)") : "")
                tip: qsTr("Project settings")
                onClicked: files.settings()
            }
            RowLayout {
                id: actions
                anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                spacing: roomy ? 6 : 2
                readonly property bool roomy: window.width >= 1160  // otherwise only the main one keeps its word
                IconButton {
                    visible: exporter.queue.length > 0
                    symbol: "queue"
                    text: exporter.running ? Math.floor(exporter.progress * 100) + "%" : exporter.waiting > 0 ? exporter.waiting : ""
                    tip: qsTr("Show the export queue")
                    onClicked: exportQueue.open()
                }
                IconButton {
                    visible: uploader.uploads.length > 0
                    symbol: "publish"
                    text: uploader.running ? Math.floor(uploader.progress * 100) + "%" : ""
                    tip: qsTr("Show the uploads to YouTube")
                    onClicked: uploadDialog.look()
                }
                IconButton { symbol: "settings"; tip: qsTr("App settings"); onClicked: appSettingsDialog.show("") }
                IconButton { symbol: "open"; text: actions.roomy ? qsTr("Open") : ""; tip: qsTr("Open clips or a project"); onClicked: files.open() }
                IconButton { symbol: "save"; text: actions.roomy ? qsTr("Save") : ""; tip: qsTr("Save your edit as a project"); enabled: project.canSave && (project.dirty || !project.hasFile); onClicked: files.save() }
                IconButton { symbol: "thumbnail"; text: actions.roomy ? qsTr("Thumbnail") : ""; tip: qsTr("Make the picture people see before they play your video"); enabled: project.sectionCount > 0 && exporter.ready; onClicked: thumbnailDialog.open() }
                IconButton { symbol: "publish"; text: actions.roomy ? qsTr("Publish") : ""; tip: qsTr("Get everything ready for YouTube"); enabled: project.sectionCount > 0; onClicked: publishDialog.open() }
                IconButton { symbol: "export"; text: qsTr("Export"); tip: project.sectionCount > 0 ? qsTr("Make the finished video") : qsTr("Save your photos"); strong: true; enabled: project.sectionCount > 0 || project.photoCount > 0; onClicked: project.sectionCount > 0 ? exportDialog.open() : photoDialog.open() }
            }
        }
        Workspace {
            id: desk
            Layout.fillWidth: true
            Layout.fillHeight: true
            picture: ColumnLayout {
                spacing: 0
                PreviewBar { visible: project.previewing; onPhotosWanted: photoDialog.open(); Layout.fillWidth: true }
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
                        onPositionChanged: mouse => { sphere.drag(mouse.x - last.x, mouse.y - last.y); last = Qt.point(mouse.x, mouse.y); steps.did("look") }
                        onWheel: wheel => sphere.fov *= Math.pow(0.999, wheel.angleDelta.y)
                        onDoubleClicked: project.resetView()
                    }
                    GaugeOverlay { anchors.fill: sphere }
                    TitleOverlay { anchors.fill: sphere }
                    TrackOverlay { view: sphere; anchors.fill: sphere }
                    BoxPicker { visible: shadow.picking; view: sphere; anchors.fill: sphere; onPicked: (x0, y0, x1, y1) => shadow.pick(x0, y0, x1, y1) }
                    FirstStepsCard { anchors { left: parent.left; bottom: parent.bottom; margins: 12 } onHelpWanted: page => window.showHelp(page) }
                    Welcome {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 460)
                        visible: !player.loaded
                        onOpenWanted: files.open()
                        onNewWanted: files.newProject()
                        onHelpWanted: page => window.showHelp(page)
                        onImportWanted: files.importClips()
                        onFindWanted: files.findClip(project.clip)
                        onRecentWanted: file => files.openFiles([file])
                    }
                }
                Transport { Layout.fillWidth: true }
            }
            timeline: Timeline { id: timeline; onMusicWanted: files.addMusic(); onSettingsWanted: tab => window.showSettings(() => inspector.openTab(tab)) }

            DockPanel {
                name: "media"; title: qsTr("Media base"); symbol: "clip"; shows: qsTr("Show the media base"); hides: qsTr("Fold the media base away")
                available: project.mediaCount > 0 || project.begun
                MediaPanel { anchors.fill: parent; onImportWanted: files.importClips(); onHighlightsWanted: highlightsDialog.open(); onFindWanted: clip => files.findClip(clip); onLooked: desk.done("media"); onCarried: (thing, x, y) => timeline.carryOver(thing, x, y); onDropped: put => timeline.letGo(put) }
            }
            DockPanel {
                name: "transitions"; title: qsTr("Transitions"); symbol: "transition"; shows: qsTr("Show the transitions"); hides: qsTr("Fold the transitions away")
                available: player.loaded || project.mediaCount > 0
                TransitionLibrary { anchors.fill: parent; timeline: timeline; onCarried: (thing, x, y) => timeline.carryOver(thing, x, y); onDropped: put => timeline.letGo(put) }
            }
            DockPanel {
                name: "effects"; title: qsTr("Effects"); symbol: "effects"; shows: qsTr("Show the effects"); hides: qsTr("Fold the effects away")
                available: player.loaded || project.mediaCount > 0
                EffectLibrary { anchors.fill: parent; timeline: timeline; onCarried: (thing, x, y) => timeline.carryOver(thing, x, y); onDropped: put => timeline.letGo(put); onSettingsWanted: tab => window.showSettings(() => inspector.openTab(tab)) }
            }
            DockPanel {
                name: "settings"; title: qsTr("Inspector"); symbol: "settings"; shows: qsTr("Show the inspector"); hides: qsTr("Fold the inspector away")
                least: 320
                helps: true
                onHelpWanted: window.showHelp()
                available: player.loaded
                Inspector { id: inspector; anchors.fill: parent; view: sphere; onApartChanged: if (apart) desk.turnTo("settings"); onAccountsWanted: appSettingsDialog.show("accounts"); onPublishWanted: publishDialog.open(); onSubtitlesWanted: files.saveSubtitles(); onEvenColorsWanted: evenDialog.open(); onMusicWanted: files.addMusic(); onRidesWanted: files.addRides() }
            }
        }
    }
}
