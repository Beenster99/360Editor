import QtQuick
import QtQuick.Controls
import "."

// Every command by name. The few shortcuts are the usual ones and are shown beside their command.
MenuBar {
    id: root
    signal newWanted()
    signal settingsWanted()
    signal appSettingsWanted(string page)
    signal recentWanted(url file)
    signal openWanted()
    signal importWanted()
    signal saveWanted()
    signal saveAsWanted()
    signal exportWanted()
    signal thumbnailWanted()
    signal publishWanted()
    signal chapterWanted()
    signal photosWanted()
    signal queueWanted()
    signal uploadsWanted()
    signal handoffWanted()
    signal musicWanted()
    signal cutWanted()
    property bool canCut: project.canSplit
    signal transcriptWanted()
    signal aiWanted(string page)
    signal changeWanted()
    signal moveWanted()
    signal evenColorsWanted()
    signal highlightsWanted()
    signal helpWanted(string page)
    signal reportWanted()
    signal quitWanted()
    required property var objects  // those on the timeline, see TimelineMenu
    property string removal  // what Delete takes off the timeline, or empty for a keyframe
    signal removeWanted()
    property var workspace  // the panels
    signal saveLayoutWanted()

    background: null
    spacing: 0
    delegate: MenuBarItem {
        id: heading
        implicitHeight: 32
        leftPadding: 10; rightPadding: 10
        contentItem: Text { text: heading.text; color: Theme.text; font.pixelSize: 13; verticalAlignment: Text.AlignVCenter }
        background: Rectangle { radius: 5; color: heading.highlighted ? Theme.raised : "transparent" }
    }

    component Entry: MenuItem {
        id: entry
        property string keys: action?.shortcut ?? ""
        implicitWidth: 260
        implicitHeight: 32
        opacity: enabled ? 1 : 0.4
        arrow: null
        contentItem: Item {
            Text { anchors.verticalCenter: parent.verticalCenter; text: entry.text; color: Theme.text; font.pixelSize: 13 }
            Text { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: entry.subMenu ? "›" : entry.keys; color: Theme.quiet; font.pixelSize: 12 }
            Icon { visible: entry.checked; anchors { right: parent.right; verticalCenter: parent.verticalCenter } name: "tick"; width: 18; height: 18 }
        }
        background: Rectangle { color: entry.highlighted ? Theme.line : "transparent"; radius: 4 }
    }
    component Drop: Menu {
        // For what takes the keyboard: a closing menu gives that back to whoever had it before.
        property var afterwards: null
        onClosed: { const next = afterwards; afterwards = null; if (next) next() }
        implicitWidth: 268
        padding: 4
        delegate: Entry {}
        background: Rectangle { color: Theme.raised; border.color: Theme.line; radius: 6 }
    }
    component Line: MenuSeparator { contentItem: Rectangle { implicitHeight: 1; color: Theme.line } }

    Drop {
        id: filing
        title: qsTr("File")
        Action { text: qsTr("New project…"); shortcut: "Ctrl+N"; onTriggered: filing.afterwards = () => root.newWanted() }
        Action { text: qsTr("Open…"); shortcut: "Ctrl+O"; onTriggered: root.openWanted() }
        Drop {
            id: recents
            title: qsTr("Open recent")
            enabled: recent.projects.length > 0
            Instantiator {
                model: recent.projects
                delegate: Entry { required property var modelData; text: modelData.name; onTriggered: root.recentWanted(modelData.url) }
                onObjectAdded: (index, entry) => recents.insertItem(index, entry)
                onObjectRemoved: (index, entry) => recents.removeItem(entry)
            }
            Line {}
            Action { text: qsTr("Clear this list"); onTriggered: recent.clear() }
        }
        Action { text: qsTr("Import clips and music…"); shortcut: "Ctrl+I"; onTriggered: root.importWanted() }
        Action { text: qsTr("Save project"); shortcut: "Ctrl+S"; enabled: project.canSave; onTriggered: root.saveWanted() }
        Action { text: qsTr("Save project as…"); enabled: project.canSave; onTriggered: root.saveAsWanted() }
        Action { text: qsTr("Project settings…"); onTriggered: filing.afterwards = () => root.settingsWanted() }
        Action { text: qsTr("App settings…"); onTriggered: filing.afterwards = () => root.appSettingsWanted("") }
        Line {}
        Action { text: qsTr("Export video…"); shortcut: "Ctrl+E"; enabled: project.sectionCount > 0; onTriggered: root.exportWanted() }
        Action { text: qsTr("Make a thumbnail…"); enabled: project.sectionCount > 0 && exporter.ready; onTriggered: filing.afterwards = () => root.thumbnailWanted() }
        Action { text: qsTr("Publish to YouTube…"); enabled: project.sectionCount > 0; onTriggered: filing.afterwards = () => root.publishWanted() }
        Action { text: qsTr("Export photos…"); enabled: project.photoCount > 0; onTriggered: filing.afterwards = () => root.photosWanted() }
        Action { text: qsTr("Export for another editor…"); enabled: project.sectionCount > 0; onTriggered: filing.afterwards = () => root.handoffWanted() }
        Action { text: qsTr("Export queue…"); onTriggered: filing.afterwards = () => root.queueWanted() }
        Action { text: qsTr("Uploads to YouTube…"); onTriggered: filing.afterwards = () => root.uploadsWanted() }
        Line {}
        Action { text: qsTr("Exit"); onTriggered: root.quitWanted() }
    }
    Drop {
        id: editing
        title: qsTr("Edit")
        Action { text: qsTr("Undo"); shortcut: "Ctrl+Z"; enabled: project.canUndo; onTriggered: project.undo() }
        Action { text: qsTr("Redo"); shortcut: "Ctrl+Y"; enabled: project.canRedo; onTriggered: project.redo() }
        Line {}
        Action { text: qsTr("Cut"); shortcut: "Ctrl+X"; enabled: root.objects.target !== null; onTriggered: root.objects.cutTarget() }
        Action { text: qsTr("Copy"); shortcut: "Ctrl+C"; enabled: root.objects.target !== null; onTriggered: root.objects.copyTarget() }
        Action { text: qsTr("Paste"); shortcut: "Ctrl+V"; enabled: project.canPaste; onTriggered: project.paste() }
        Line {}
        Action { text: root.objects.cutting ? qsTr("Put the cut tool away") : qsTr("Cut tool"); enabled: project.section >= 0; onTriggered: root.objects.cutting = !root.objects.cutting }
        Action { text: qsTr("Split at the playhead"); shortcut: "Ctrl+B"; enabled: root.canCut; onTriggered: root.cutWanted() }
        Action { text: qsTr("Split the sound to its own track"); enabled: { project.settingsVersion; return project.canSplitSound(project.section) } onTriggered: project.splitSound(project.section) }
        Action { text: qsTr("Start here"); enabled: player.loaded; onTriggered: project.trimStartHere() }
        Action { text: qsTr("End here"); enabled: player.loaded; onTriggered: project.trimEndHere() }
        Action { text: qsTr("Clear trim"); enabled: project.trimmed; onTriggered: project.clearTrim() }
        Line {}
        Action { text: qsTr("Change this move…"); enabled: player.is360 && project.moveKey >= 0; onTriggered: editing.afterwards = () => root.moveWanted() }
        Action { text: qsTr("Transition at the nearest cut…"); enabled: project.section >= 0; onTriggered: editing.afterwards = () => root.changeWanted() }
        Line {}
        // What is chosen on the timeline goes before the keyframe under the playhead.
        Action {
            text: root.removal || qsTr("Remove keyframe")
            shortcut: "Delete"
            enabled: root.removal !== "" || project.currentKey >= 0
            onTriggered: root.removeWanted()
        }
        Action { text: project.inSpace ? qsTr("Close the empty space at the playhead") : qsTr("Remove the section at the playhead"); enabled: project.section >= 0; onTriggered: project.removeSection(project.section) }
    }
    Drop {
        id: adding
        title: qsTr("Add")
        Action { text: qsTr("Keyframe"); enabled: player.is360 && project.currentKey < 0; onTriggered: project.addKeyframe() }
        Action { text: qsTr("Title"); enabled: project.section >= 0; onTriggered: adding.afterwards = () => project.addTitle() }
        Action { text: qsTr("Music…"); enabled: project.sectionCount > 0; onTriggered: root.musicWanted() }
        Action { text: qsTr("Transcript and captions"); enabled: player.loaded; onTriggered: root.transcriptWanted() }
        Action { text: qsTr("Speed and route from GPS"); enabled: project.section >= 0; onTriggered: gps.open = true }
        Action { text: qsTr("Chapter"); enabled: project.section >= 0; onTriggered: adding.afterwards = () => root.chapterWanted() }
        Line {}
        // In the order of e360::TrackKind.
        Action { text: qsTr("Video track"); onTriggered: project.addTrack(0) }
        Action { text: qsTr("Photo track"); onTriggered: project.addTrack(1) }
        Action { text: qsTr("Text track"); onTriggered: project.addTrack(2) }
        Action { text: qsTr("Audio track"); onTriggered: project.addTrack(3) }
    }
    Drop {
        id: tools
        title: qsTr("Tools")
        Action { text: qsTr("Find highlights…"); enabled: highlights.ready || highlights.running; onTriggered: tools.afterwards = () => root.highlightsWanted() }
        Action { text: qsTr("Even out colour across clips…"); enabled: colors.clipCount > 1; onTriggered: tools.afterwards = () => root.evenColorsWanted() }
        Action { text: light.making ? qsTr("Stop making light copies") : qsTr("Make light copies"); enabled: light.making || (light.large > light.ready && !light.deleting); onTriggered: light.making ? light.stop() : light.make() }
        Line {}
        Action { text: qsTr("Use this view for all photos"); enabled: project.previewing && player.photo && player.is360 && project.photoCount > 1; onTriggered: project.photosLikeThis(true, false) }
        Action { text: qsTr("Use these colours and effects for all photos"); enabled: project.previewing && player.photo && project.photoCount > 1; onTriggered: project.photosLikeThis(false, true) }
    }
    Drop {
        title: qsTr("View")
        // In the order of e360::ViewPreset.
        Action { text: qsTr("Linear"); enabled: player.is360; onTriggered: project.applyPreset(0) }
        Action { text: qsTr("Dewarp"); enabled: player.is360; onTriggered: project.applyPreset(1) }
        Action { text: qsTr("Ultra wide"); enabled: player.is360; onTriggered: project.applyPreset(2) }
        Action { text: qsTr("Tiny planet"); enabled: player.is360; onTriggered: project.applyPreset(3) }
        Action { text: qsTr("Crystal ball"); enabled: player.is360; onTriggered: project.applyPreset(4) }
        Line {}
        Action { text: qsTr("Reset view"); enabled: player.is360; onTriggered: project.resetView() }
    }
    Drop {
        title: qsTr("Playback")
        Action { text: player.playing ? qsTr("Pause") : qsTr("Play"); shortcut: "Space"; enabled: player.loaded; onTriggered: project.togglePlay() }
        Line {}
        Action { text: qsTr("Back one frame"); shortcut: "Left"; enabled: player.loaded; onTriggered: project.step(-1) }
        Action { text: qsTr("Forward one frame"); shortcut: "Right"; enabled: player.loaded; onTriggered: project.step(1) }
        Action { text: qsTr("Go to the start"); shortcut: "Home"; enabled: player.loaded; onTriggered: project.goTo(0) }
        Action { text: qsTr("Go to the end"); shortcut: "End"; enabled: player.loaded; onTriggered: project.goTo(project.length) }
    }
    Drop {
        id: arranging
        title: qsTr("Window")
        // A tick for each panel that is there.
        Instantiator {
            model: root.workspace.begun ? root.workspace.panels.length : 0
            delegate: Entry {
                required property int index
                readonly property var panel: root.workspace.panels[index]
                text: panel.title
                checked: !root.workspace.hidden(panel.name)
                onTriggered: checked ? root.workspace.hide(panel.name) : root.workspace.show(panel.name)
            }
            onObjectAdded: (index, entry) => arranging.insertItem(index, entry)
            onObjectRemoved: (index, entry) => arranging.removeItem(entry)
        }
        Line {}
        Drop {
            id: layouts
            title: qsTr("Layouts")
            Repeater {
                model: root.workspace.ready
                Entry { required property var modelData; text: modelData.name; checked: root.workspace.same(modelData); onTriggered: root.workspace.use(modelData) }
            }
            Line { visible: root.workspace.own.length > 0; height: visible ? implicitHeight : 0 }
            Instantiator {
                model: root.workspace.own
                delegate: Entry { required property var modelData; text: modelData.name; checked: root.workspace.same(modelData); onTriggered: root.workspace.use(modelData) }
                onObjectAdded: (index, entry) => layouts.insertItem(root.workspace.ready.length + 1 + index, entry)
                onObjectRemoved: (index, entry) => layouts.removeItem(entry)
            }
        }
        Action { text: qsTr("Save this layout…"); onTriggered: arranging.afterwards = () => root.saveLayoutWanted() }
        Action { text: qsTr("Reset the layout"); onTriggered: root.workspace.use(root.workspace.ready[0]) }
        Line {}
        Action { text: qsTr("Left side down to the bottom"); checkable: true; checked: root.workspace.layout.tall.left ?? false; onTriggered: root.workspace.stretch("left") }
        Action { text: qsTr("Right side down to the bottom"); checkable: true; checked: root.workspace.layout.tall.right ?? false; onTriggered: root.workspace.stretch("right") }
    }
    Drop {
        id: helping
        title: qsTr("AI")
        Action { text: qsTr("Edit by describing…"); enabled: player.loaded; onTriggered: helping.afterwards = () => root.aiWanted("edit") }
        Action { text: qsTr("Search your clips…"); enabled: player.loaded; onTriggered: helping.afterwards = () => root.aiWanted("search") }
        Action { text: qsTr("Write title and chapters…"); enabled: player.loaded; onTriggered: helping.afterwards = () => root.aiWanted("write") }
        Action { text: qsTr("Make a voice-over…"); enabled: player.loaded; onTriggered: helping.afterwards = () => root.aiWanted("voice") }
        Line {}
        Action { text: qsTr("Keys, model and cost…"); onTriggered: helping.afterwards = () => root.appSettingsWanted("accounts") }
    }
    Drop {
        id: telling
        title: qsTr("Help")
        Action { text: qsTr("Help"); shortcut: "F1"; onTriggered: root.helpWanted("") }
        Line {}
        Action { text: qsTr("First steps"); enabled: player.loaded; onTriggered: steps.again() }
        Action { text: qsTr("Your first video"); onTriggered: root.helpWanted("19-first-video") }
        Action { text: qsTr("The window, button by button"); onTriggered: root.helpWanted("20-window") }
        Action { text: qsTr("How do I…?"); onTriggered: root.helpWanted("21-how-do-i") }
        Action { text: qsTr("Keys and mouse"); onTriggered: root.helpWanted("22-keys") }
        Action { text: qsTr("When something looks wrong"); onTriggered: root.helpWanted("04-problems") }
        Line {}
        Action { text: qsTr("Save a problem report…"); onTriggered: root.reportWanted() }
        Action { text: qsTr("What is new"); onTriggered: root.helpWanted("RELEASE_NOTES") }
        Line {}
        Action { text: qsTr("About 360Editor %1…").arg(appVersion); onTriggered: telling.afterwards = () => root.appSettingsWanted("about") }
    }
}
