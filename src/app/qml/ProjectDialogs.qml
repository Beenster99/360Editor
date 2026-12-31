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

    function open() { startIn(picker); picker.open() }
    // Looks first in the footage folder, if there is one. After that the window remembers where the person went.
    property var started: ({})
    function startIn(dialog) {
        const folder = appSettings.wanted("footage") ? appSettings.folder("footage") : ""
        if (folder && started[dialog.title] !== folder) dialog.currentFolder = appSettings.folders.find(f => f.id === "footage").url
        started[dialog.title] = folder
    }
    // Clips opened into an empty project are its first clips, so nothing is lost.
    function openFiles(files) {
        const list = Array.from(files), clips = list.filter(f => !isRide(f)), found = list.filter(isRide)
        const go = () => { if (clips.length > 0) project.openAll(clips); if (found.length > 0) gps.add(found) }
        if (clips.length === 0 || project.begun && project.mediaCount === 0 && !list.some(isProject)) go()
        else ifSafe(go)
    }
    function newProject() { ifSafe(() => settingsDialog.openNew()) }
    function settings() { settingsDialog.openCurrent() }
    function isProject(file) { return file.toString().toLowerCase().endsWith(".360project") }
    function importClips() { startIn(importer); importer.open() }
    function addMusic() { music.open() }
    function saveSubtitles() {
        subtitles.selectedFile = transcript.suggestedFile()
        subtitles.open()
    }
    function findClip(clip) { finder.lost = clip; finder.open() }
    function addRides() { rides.open() }
    function isRide(file) { return /\.(gpx|fit|tcx)$/i.test(file.toString()) }
    // What is imported or dropped joins the project that is open, in the media base. A project replaces it.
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
        if (project.changedElsewhere()) { overwrite.open(); return }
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

    readonly property string video: "osv lrf mp4 mov m4v mkv avi wmv webm mts m2ts ts mpg mpeg 3gp"
    readonly property string pictures: "jpg jpeg png tif tiff webp bmp"  // those that can be opened, see loadPhoto
    readonly property string sounds: "mp3 wav m4a aac flac ogg opus wma aif aiff"  // as in isSoundFile
    readonly property string recordings: "gpx fit tcx"
    function endings(kinds) { return kinds.split(" ").map(k => "*." + k + " *." + k.toUpperCase()).join(" ") }
    readonly property string clipFilter: qsTr("Video") + " (" + endings(video) + ")"
    readonly property string photoFilter: qsTr("Photos") + " (" + endings(pictures) + ")"
    readonly property string bothFilter: qsTr("Clips and photos") + " (" + endings(video + " " + pictures) + ")"
    readonly property string soundFilter: qsTr("Sound") + " (" + endings(sounds) + ")"
    readonly property string rideFilter: qsTr("GPS recordings") + " (" + endings(recordings) + ")"
    readonly property string anyFilter: qsTr("All media") + " (" + endings([video, pictures, sounds, recordings].join(" ")) + ")"
    readonly property string openFilter: qsTr("Projects and all media") + " (*.360project " + endings([video, pictures, sounds, recordings].join(" ")) + ")"
    readonly property string projectFilter: qsTr("360Editor project (*.360project)")

    ProjectSettings { id: settingsDialog; onHelpWanted: root.helpWanted() }
    FileDialog {
        id: picker
        title: qsTr("Open clips or a project")
        fileMode: FileDialog.OpenFiles
        nameFilters: [root.openFilter, root.projectFilter, root.clipFilter, root.photoFilter, root.soundFilter, qsTr("All files (*)")]
        onAccepted: root.openFiles(selectedFiles)
    }
    FileDialog {
        id: importer
        title: qsTr("Import clips, photos and music")
        fileMode: FileDialog.OpenFiles
        nameFilters: [root.anyFilter, root.clipFilter, root.photoFilter, root.soundFilter, root.rideFilter, qsTr("All files (*)")]
        onAccepted: root.drop(selectedFiles)
    }
    FileDialog {
        id: music
        title: qsTr("Add music")
        fileMode: FileDialog.OpenFiles
        nameFilters: [root.soundFilter, qsTr("All files (*)")]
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
        nameFilters: [root.rideFilter, qsTr("All files (*)")]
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
        property string lost  // a clip of the open project, or empty while a project waits to be opened
        title: qsTr("Find the clip")
        nameFilters: [root.bothFilter, root.clipFilter, root.photoFilter, qsTr("All files (*)")]
        onAccepted: lost ? project.findClip(lost, selectedFile) : project.locateClip(selectedFile)
    }

    // A question with its answers in its lower right corner, the usual one last. Escape is always the harmless answer.
    component Question: Dialog {
        id: question
        property string heading
        property alias text: words.text
        default property alias answers: row.data
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(460, parent ? parent.width - 40 : 460)
        modal: true
        padding: 20
        background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
        contentItem: ColumnLayout {
            spacing: Theme.gap
            Label { text: question.heading; color: Theme.text; font.pixelSize: 18; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true }
            Label { id: words; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.text }
            RowLayout { id: row; spacing: 8; Layout.alignment: Qt.AlignRight; Layout.topMargin: 4 }
        }
    }
    Question {
        id: unsaved
        heading: qsTr("Save your changes?")
        text: qsTr("If you don't save, your keyframes, trim and other changes will be lost. Your footage is not affected.")
        onRejected: root.afterSaving = null
        PushButton { text: qsTr("Cancel"); onClicked: unsaved.reject() }
        PushButton { text: qsTr("Don't save"); onClicked: { unsaved.close(); root.finish() } }
        PushButton { text: qsTr("Save"); highlighted: true; onClicked: { unsaved.accept(); root.save() } }
    }
    // Work that a crash or a power cut left behind. Closing the question keeps it for the next start.
    Question {
        id: leftBehind
        heading: qsTr("Carry on with your unsaved work?")
        text: qsTr("360Editor closed before “%1” was saved. This is your work as it was at %2. Your own project file has not been changed.").arg(recovery.found).arg(recovery.foundWhen)
        onClosed: root.tellCrash()
        PushButton { text: qsTr("Delete it"); onClicked: { recovery.forget(); leftBehind.close() } }
        PushButton { text: qsTr("Not now"); onClicked: leftBehind.close() }
        PushButton { text: qsTr("Open unsaved work"); highlighted: true; onClicked: { leftBehind.close(); root.ifSafe(() => recovery.open()) } }
    }
    // Said once, after the question above, because that work matters more.
    function tellCrash() { if (journal.crashed && !leftBehind.visible) crashed.open() }
    function saveReport() { reporter.selectedFile = journal.suggestedFile(); reporter.open() }
    Component.onCompleted: Qt.callLater(tellCrash)  // once it is known whether there is unsaved work
    Question {
        id: crashed
        heading: qsTr("360Editor crashed last time")
        text: qsTr("Sorry about that. A report says what the program was doing. It is a text file that stays on this computer until you pass it on. It names your clips and folders, but holds none of your footage.")
        onClosed: journal.told()
        PushButton { text: qsTr("Close"); onClicked: crashed.reject() }
        PushButton { text: qsTr("Save the report…"); highlighted: true; onClicked: { crashed.accept(); root.saveReport() } }
    }
    FileDialog {
        id: reporter
        title: qsTr("Save a problem report")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text (*.txt)")]
        onAccepted: if (!journal.save(selectedFile)) { problem.text = qsTr("The report could not be saved there. Try another folder."); problem.open() }
    }
    Connections {
        target: recovery
        function onChanged() { if (recovery.found) leftBehind.open() }
        function onFailed() {
            problem.text = qsTr("The copy of your unsaved work, for after a crash, can't be written. The disk may be full. Save your project now and then until there is room again.")
            problem.open()
        }
    }
    Question {
        id: problem
        heading: qsTr("That didn't work")
        PushButton { text: qsTr("OK"); highlighted: true; onClicked: problem.accept() }
    }
    Question {
        id: overwrite
        heading: qsTr("Replace the newer project?")
        text: qsTr("“%1” was saved somewhere else since you opened it here, perhaps in another window. Replacing it loses what was changed there.").arg(project.name)
        onRejected: root.afterSaving = null
        PushButton { text: qsTr("Cancel"); onClicked: overwrite.reject() }
        PushButton { text: qsTr("Replace it"); onClicked: { overwrite.accept(); if (project.save()) root.finish() } }
        PushButton { text: qsTr("Save as another"); highlighted: true; onClicked: { overwrite.accept(); root.saveAs() } }
    }
    Question {
        id: missing
        property string path
        heading: qsTr("A clip has moved")
        text: qsTr("This project uses a clip that is no longer here:\n%1\n\nShow where it is now. Others that moved to the same folder are then found too. Or open the project without it: its place on the timeline is kept, and you can find it later.").arg(path)
        PushButton { text: qsTr("Cancel"); onClicked: missing.reject() }
        PushButton { text: qsTr("Open without it"); onClicked: { missing.accept(); project.openWithout() } }
        PushButton { text: qsTr("Find the clip"); highlighted: true; onClicked: { missing.accept(); finder.lost = ""; finder.open() } }
    }
    Connections {
        target: project
        function onFailed(message) { root.afterSaving = null; problem.text = message; problem.open() }
        function onClipMissing(path) {
            missing.path = path
            missing.open()
        }
    }
}
