import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// Opening, saving and the questions that go with them.
Item {
    id: root
    property var afterSaving: null
    signal helpWanted()

    function open() { picker.open() }
    // Clips opened into an empty project are its first clips, so nothing is lost.
    function openFiles(files) {
        const list = Array.from(files)
        if (project.begun && project.mediaCount === 0 && !list.some(isProject)) project.openAll(list)
        else ifSafe(() => project.openAll(list))
    }
    function newProject() { ifSafe(() => settingsDialog.openNew()) }
    function settings() { settingsDialog.openCurrent() }
    function isProject(file) { return file.toString().toLowerCase().endsWith(".360project") }
    function importClips() { importer.open() }
    function addMusic() { music.open() }
    function saveSubtitles() {
        subtitles.selectedFile = transcript.suggestedFile()
        subtitles.open()
    }
    function addRides() { rides.open() }
    function isRide(file) { return /\.(gpx|fit|tcx)$/i.test(file) }
    // Clips join the project that is open. A project replaces it.
    function drop(files) {
        const list = Array.from(files), clips = list.filter(f => !isRide(f)), found = list.filter(isRide)
        if (list.some(isProject)) openFiles(list)
        else if (clips.length > 0) project.importClips(clips)
        if (found.length > 0) gps.add(found)
    }
    // Runs `action` at once, or after asking about work that would be lost.
    function ifSafe(action) {
        if (!project.dirty) { action(); return }
        afterSaving = action
        unsaved.open()
    }
    function save() {
        if (!project.canSave) return
        if (!project.hasFile) { saveAs(); return }
        if (project.save()) finish()
    }
    function saveAs() {
        if (!project.canSave) return
        saver.selectedFile = project.suggestedFile()
        saver.open()
    }
    function finish() {
        const action = afterSaving
        afterSaving = null
        if (action) action()
    }

    readonly property string clipFilter: qsTr("Video (*.osv *.lrf *.mp4 *.mov *.m4v *.mkv *.OSV *.LRF *.MP4 *.MOV)")
    readonly property string photoFilter: qsTr("Photos (*.jpg *.jpeg *.png *.tif *.tiff *.webp *.JPG *.JPEG *.PNG)")
    readonly property string bothFilter: qsTr("Clips and photos (*.osv *.lrf *.mp4 *.mov *.m4v *.mkv *.OSV *.LRF *.MP4 *.MOV *.jpg *.jpeg *.png *.tif *.tiff *.webp *.JPG *.JPEG *.PNG)")
    readonly property string projectFilter: qsTr("360Editor project (*.360project)")

    ProjectSettings { id: settingsDialog; onHelpWanted: root.helpWanted() }
    FileDialog {
        id: picker
        title: qsTr("Open clips or a project")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Clips, photos and projects (*.360project *.osv *.lrf *.mp4 *.mov *.m4v *.mkv *.OSV *.LRF *.MP4 *.MOV *.jpg *.jpeg *.png *.tif *.tiff *.webp *.JPG *.JPEG *.PNG)"), root.projectFilter, root.clipFilter, root.photoFilter, qsTr("All files (*)")]
        onAccepted: root.openFiles(selectedFiles)
    }
    FileDialog {
        id: importer
        title: qsTr("Import clips")
        fileMode: FileDialog.OpenFiles
        nameFilters: [root.bothFilter, root.clipFilter, root.photoFilter, qsTr("All files (*)")]
        onAccepted: project.importClips(selectedFiles)
    }
    FileDialog {
        id: music
        title: qsTr("Add music")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Sound (*.mp3 *.wav *.m4a *.aac *.flac *.ogg *.opus *.wma *.aif *.aiff *.MP3 *.WAV *.M4A)"), qsTr("All files (*)")]
        onAccepted: project.addMusic(selectedFiles)
    }
    FileDialog {
        id: subtitles
        title: qsTr("Save subtitles")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "srt"
        nameFilters: [qsTr("Subtitles (*.srt)")]
        onAccepted: transcript.saveSubtitles(selectedFile)
    }
    FileDialog {
        id: rides
        title: qsTr("Add a recorded ride")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("GPS recordings (*.gpx *.fit *.tcx *.GPX *.FIT *.TCX)"), qsTr("All files (*)")]
        onAccepted: gps.add(selectedFiles)
    }
    FileDialog {
        id: saver
        title: qsTr("Save project")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "360project"
        nameFilters: [root.projectFilter]
        onAccepted: if (project.saveAs(selectedFile)) root.finish()
        onRejected: root.afterSaving = null
    }
    FileDialog {
        id: finder
        title: qsTr("Find the clip")
        nameFilters: [root.bothFilter, root.clipFilter, root.photoFilter, qsTr("All files (*)")]
        onAccepted: project.locateClip(selectedFile)
    }

    component Question: Dialog {
        property alias text: words.text
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: 420
        Label { id: words; width: parent.width; wrapMode: Text.Wrap; color: Theme.text }
    }
    Question {
        id: unsaved
        title: qsTr("Save your changes?")
        text: qsTr("If you don't save, your keyframes, trim and other changes will be lost. Your footage is not affected.")
        standardButtons: Dialog.Save | Dialog.Discard | Dialog.Cancel
        onAccepted: root.save()
        onDiscarded: { close(); root.finish() }
        onRejected: root.afterSaving = null
    }
    // Work that a crash or a power cut left behind. Closing the question keeps it for the next start.
    Dialog {
        id: leftBehind
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 460
        modal: true
        padding: 20
        background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
        contentItem: ColumnLayout {
            spacing: Theme.gap
            Label { text: qsTr("Carry on with your unsaved work?"); color: Theme.text; font.pixelSize: 18; font.bold: true }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.text
                text: qsTr("360Editor closed before “%1” was saved. This is your work as it was at %2. Your own project file has not been changed.").arg(recovery.found).arg(recovery.foundWhen)
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                PushButton { text: qsTr("Delete it"); onClicked: { recovery.forget(); leftBehind.close() } }
                PushButton { text: qsTr("Not now"); onClicked: leftBehind.close() }
                PushButton { text: qsTr("Open unsaved work"); highlighted: true; onClicked: { leftBehind.close(); root.ifSafe(() => recovery.open()) } }
            }
        }
    }
    Connections {
        target: recovery
        function onChanged() { if (recovery.found) leftBehind.open() }
    }
    Question {
        id: problem
        title: qsTr("That didn't work")
        standardButtons: Dialog.Ok
    }
    Question {
        id: missing
        title: qsTr("A clip has moved")
        standardButtons: Dialog.Open | Dialog.Cancel
        onAccepted: finder.open()
    }
    Connections {
        target: project
        function onFailed(message) { root.afterSaving = null; problem.text = message; problem.open() }
        function onClipMissing(path) {
            missing.text = qsTr("This project uses a clip that is no longer at\n%1\n\nChoose Open to show where it is now.").arg(path)
            missing.open()
        }
    }
}
