import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import "."

// Opening, saving and the questions that go with them.
Item {
    id: root
    property var afterSaving: null

    function open() { picker.open() }
    function openFile(file) { ifSafe(() => project.open(file)) }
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
    readonly property string projectFilter: qsTr("360Editor project (*.360project)")

    FileDialog {
        id: picker
        title: qsTr("Open a clip or project")
        nameFilters: [qsTr("Clips and projects (*.360project *.osv *.lrf *.mp4 *.mov *.m4v *.mkv *.OSV *.LRF *.MP4 *.MOV)"), root.projectFilter, root.clipFilter, qsTr("All files (*)")]
        onAccepted: root.openFile(selectedFile)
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
        nameFilters: [root.clipFilter, qsTr("All files (*)")]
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
    Question {
        id: problem
        title: qsTr("That didn't work")
        standardButtons: Dialog.Ok
    }
    Question {
        id: missing
        title: qsTr("The clip has moved")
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

    Shortcut { sequences: [StandardKey.Save]; onActivated: root.save() }
    Shortcut { sequence: "Ctrl+Shift+S"; onActivated: root.saveAs() }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: project.undo() }
    Shortcut { sequences: ["Ctrl+Y", "Ctrl+Shift+Z"]; onActivated: project.redo() }
    Shortcut { sequence: "K"; onActivated: project.addKeyframe() }
    Shortcut { sequence: "Delete"; onActivated: project.removeKeyframe(project.currentKey) }
    Shortcut { sequence: ","; onActivated: project.goToKeyframe(-1) }
    Shortcut { sequence: "."; onActivated: project.goToKeyframe(1) }
    Shortcut { sequence: "I"; onActivated: project.trimStartHere() }
    Shortcut { sequence: "O"; onActivated: project.trimEndHere() }
}
