import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// What can be done with the things on the timeline: the menu under the right mouse button, and which of them is chosen,
// for Delete. Whatever has a property `thing` can be found here, a kind and an index, and gets its menu in entriesOf.
Item {
    id: root
    required property var timeline
    signal settingsWanted(string tab)

    // What is chosen: a section, cut, chapter or following. The project knows of a chosen title or music itself.
    property string kind: ""
    property int index: -1
    function chosen(what, i) { return kind === what && index === i }
    function pick(what, i) {
        project.title = what === "title" ? i : -1
        project.music = what === "music" || what === "sound" ? i : -1
        index = i
        kind = ["section", "space", "cut", "chapter", "following"].includes(what) ? what : ""
        timeline.forceActiveFocus()  // or Delete would go to the words of a title
    }
    function unpick() { kind = "" }
    // The same as the project calls it, for cutting, copying and so on. Null when nothing like that is chosen.
    function nameFor(thing) { return ({ section: "section", title: "title", music: "music", sound: "music" })[thing?.kind] ?? "" }
    readonly property var target: project.previewing ? null : project.title >= 0 ? { what: "title", index: project.title } : project.music >= 0 ? { what: "music", index: project.music }
        : kind === "section" ? { what: "section", index: index } : null
    function cutTarget() { if (target) project.cut(target.what, target.index) }
    function copyTarget() { if (target) project.copy(target.what, target.index) }

    // The cut tool: while it is chosen, a click cuts. It stays until it is put away.
    property bool cutting: false
    readonly property bool cuttable: project.section >= 0
    onCuttableChanged: if (!cuttable) cutting = false
    Shortcut { sequence: "Escape"; enabled: root.cutting && !shadow.picking && !tracker.picking && !tracker.running; onActivated: root.cutting = false }

    // Asks first when more goes than what was clicked.
    function removeFile(file) { project.usesOf(file) > 1 ? asking.ask(file) : project.removeFromBase(file) }
    Popup {
        id: asking
        property string file
        property int uses
        function ask(of) { file = of; uses = project.usesOf(of); open() }
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        padding: 18
        width: 400
        background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 8 }
        contentItem: ColumnLayout {
            spacing: 12
            Label { text: qsTr("Remove from the media base?"); color: Theme.text; font { pixelSize: 15; bold: true } }
            Label {
                text: qsTr("%1 is on the timeline in %2 places. They all go with it. Your file stays on your computer, and Undo brings everything back.").arg(asking.file.split(/[\\/]/).pop()).arg(asking.uses)
                color: Theme.text; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                PushButton { text: qsTr("Cancel"); onClicked: asking.close() }
                PushButton { text: qsTr("Remove all of them"); highlighted: true; onClicked: { asking.close(); project.removeFromBase(asking.file) } }
            }
        }
    }
    LengthPopup { id: lengthening; parent: Overlay.overlay; anchors.centerIn: parent }
    // Once the playhead is elsewhere or something was added or taken away, the choice may not mean what it did.
    readonly property string place: [project.section, project.sectionCount, project.keyCount, timeline.flags.length, project.previewing, project.title, project.music].join()
    onPlaceChanged: unpick()

    // What Delete takes away, in words. Empty when nothing is chosen: then it is the keyframe under the playhead.
    readonly property string words: project.previewing ? "" : project.title >= 0 ? qsTr("Remove this title") : project.music >= 0 ? (timeline.pieces[project.music]?.link ? qsTr("Remove this sound") : qsTr("Remove this music"))
        : kind === "section" ? qsTr("Remove this section") : kind === "space" ? qsTr("Close this empty space") : kind === "chapter" ? qsTr("Remove this chapter") : kind === "following" ? qsTr("Stop following the subject")
        : kind === "cut" && changes(index) ? qsTr("Remove this transition") : ""
    function removeChosen() {
        if (words === "") project.removeKeyframe(project.currentKey)
        else if (project.title >= 0) project.removeTitle(project.title)
        else if (project.music >= 0) project.removeMusic(project.music)
        else remove(kind, index)
    }
    function remove(what, i) {
        if (what === "section" || what === "space") project.removeSection(i)
        else if (what === "chapter") project.removeChapter(i)
        else if (what === "following") project.stopFollowing()
        else if (what === "cut") i === timeline.count ? project.fadeOut = 0 : project.setEntrance(i, 0, timeline.parts[i].entranceSeconds)
    }
    function changes(cut) { return cut === timeline.count ? timeline.fadeOut > 0 : (timeline.parts[cut]?.entrance ?? 0) !== 0 }

    // The topmost thing at a point of `item`, or null.
    function find(item, x, y) {
        const all = Array.from(item.children).map((child, i) => ({ child: child, i: i })).sort((a, b) => b.child.z - a.child.z || b.i - a.i)
        for (const { child } of all) {
            if (!child.visible) continue
            const p = child.mapFromItem(item, x, y), inside = p.x >= 0 && p.y >= 0 && p.x < child.width && p.y < child.height
            if (child.clip && !inside) continue
            const found = find(child, p.x, p.y)
            if (found) return found
            if (inside && child.thing) return child
        }
        return null
    }

    // Goes to a moment in another section. In the one at the playhead, the playhead stays where the person put it.
    function enter(section, seconds) { if (project.section !== section) project.goTo(seconds) }
    // Another clip may still be opening when its section has only just been gone to.
    property var waiting: null
    function soon(run) { player.loading ? waiting = run : run() }
    Connections {
        target: player
        function onClipChanged() { if (!player.loading && root.waiting) { const run = root.waiting; root.waiting = null; Qt.callLater(run) } }
    }

    function open(over, x, y, seconds) {
        const item = find(over, x, y), what = item?.thing ?? { kind: "", index: -1 }
        const i = what.index
        player.pause()
        waiting = null
        if (what.kind === "section" || what.kind === "space" || what.kind === "following") enter(i, seconds)
        else if (what.kind === "key") item.goHere()
        else if (what.kind === "speech") project.goTo(item.part.start)
        if (what.kind !== "" && what.kind !== "used" && what.kind !== "highlight") pick(what.kind, i)
        while (menu.count > 0) menu.itemAt(0).subMenu ? menu.removeMenu(menu.itemAt(0).subMenu) : menu.removeItem(menu.itemAt(0))
        fill(menu, entriesOf(what.kind, i, item, seconds))
        menu.popup(over, x, y)
    }

    // Each has: text, run, and if need be: when (whether it can be used), keys (that do the same), items (a menu of its own), swatch (a colour). A null is a line.
    function entriesOf(what, i, item, at) {
        const t = timeline, now = project.now
        const last = (text, run) => ({ text: text, run: run, keys: qsTr("Del") })
        // What every clip, title and piece of sound can do. `at` is where the mouse is.
        const name = nameFor({ kind: what }), file = name ? project.fileOf(name, i) : "", label = what === "section" ? t.parts[i].label : what === "title" ? t.titles[i].label : name ? t.pieces[i].label : ""
        const paste = { text: qsTr("Paste"), keys: "Ctrl+V", when: () => project.canPaste, run: () => project.paste() }
        const copying = [
            { text: qsTr("Cut"), keys: "Ctrl+X", run: () => project.cut(name, i) },
            { text: qsTr("Copy"), keys: "Ctrl+C", run: () => project.copy(name, i) },
            paste, null
        ]
        const splits = [
            { text: qsTr("Split here"), when: () => project.canCutAt(name, i, at), run: () => project.cutAt(name, i, at) },
            { text: qsTr("Split at the playhead"), keys: "Ctrl+B", when: () => project.canCutAt(name, i, now), run: () => project.cutAt(name, i, now) }
        ]
        const length = { text: qsTr("Change length…"), run: () => lengthening.show(name, i, name !== "section" || t.parts[i].photo) }
        const colours = { text: qsTr("Clip colour"), items: [{ text: qsTr("Normal"), keys: label ? "" : "✓", run: () => project.setLabel(name, i, "") }, null,
            ...Theme.labels.map(l => ({ text: l.name, swatch: l.color, keys: l.id === label ? "✓" : "", run: () => project.setLabel(name, i, l.id) }))] }
        const leave = { text: qsTr("Remove from the media base"), when: () => project.canRemoveFromBase(file), run: () => removeFile(file) }
        const keyframe = { text: qsTr("Add a keyframe at the playhead"), when: () => player.is360 && project.currentKey < 0, run: () => project.addKeyframe() }
        const trims = [
            { text: qsTr("Start at the playhead"), run: () => project.trimStartHere() },
            { text: qsTr("End at the playhead"), run: () => project.trimEndHere() },
            { text: qsTr("Clear trim"), when: () => project.trimmed, run: () => project.clearTrim() }
        ]
        // A title or music, which has the same ends to move as with the mouse.
        const strip = () => {
            const end = item.start + item.seconds
            return [
                { text: qsTr("Move to the playhead"), run: () => item.changed(now, item.seconds) },
                { text: qsTr("Start at the playhead"), when: () => now < end - 0.2, run: () => item.changed(now, end - now) },
                { text: qsTr("End at the playhead"), when: () => now > item.start + 0.2, run: () => item.changed(item.start, now - item.start) },
                null
            ]
        }
        const back = link => ({ text: qsTr("Put the sound back into the clip"), run: () => project.joinSound(link) })
        switch (what) {
        case "section":
            return [
                ...copying, ...splits,
                t.parts[i].soundLink ? back(t.parts[i].soundLink) : { text: qsTr("Split the sound to its own track"), when: () => project.canSplitSound(i), run: () => project.splitSound(i) },
                null,
                { text: qsTr("Change speed"), when: () => !player.photo, items: [
                    ...[0.25, 0.5, 1, 2, 4, 8].map(s => ({ text: s === 1 ? qsTr("Normal speed") : s + "×", keys: t.parts[i].speed === s && t.parts[i].speedAtEnd === s ? "✓" : "", run: () => project.setSpeed(s, s) })),
                    null, { text: qsTr("Another speed…"), run: () => settingsWanted("clip") }
                ] },
                length, colours,
                { text: qsTr("Trim"), items: trims },
                keyframe,
                { text: qsTr("Settings"), items: [
                    { text: qsTr("View"), when: () => player.is360, run: () => settingsWanted("view") },
                    { text: qsTr("Colour"), run: () => settingsWanted("color") },
                    { text: qsTr("Effects"), run: () => settingsWanted("effects") },
                    { text: qsTr("Sound"), when: () => !player.photo, run: () => settingsWanted("sound") },
                    { text: player.photo ? qsTr("Clip") : qsTr("Speed"), run: () => settingsWanted("clip") }
                ] },
                { text: i === 0 ? qsTr("How the video starts…") : qsTr("Transition before it…"), run: () => t.editCut(i) },
                { text: i + 1 === t.count ? qsTr("How the video ends…") : qsTr("Transition after it…"), run: () => t.editCut(i + 1) },
                null,
                { text: qsTr("Move earlier"), when: () => i > 0, run: () => project.moveSection(i, i - 1) },
                { text: qsTr("Move later"), when: () => i + 1 < t.count, run: () => project.moveSection(i, i + 1) },
                null, last(qsTr("Delete"), () => remove("section", i)), leave
            ]
        case "space":
            return [paste, null, { text: qsTr("Change length…"), run: () => lengthening.show("section", i, true) }, last(qsTr("Close this empty space"), () => remove("space", i)), null,
                { text: qsTr("Fit the whole timeline"), when: () => !t.fitted, run: () => t.fit() }]
        case "clip":
            return [...trims, null, keyframe, null,
                { text: qsTr("Add to timeline"), run: () => project.addToTimeline(project.media.findIndex(c => c.current)) }]
        case "used":
            return [{ text: qsTr("Go to this section"), run: () => project.backToTimeline(i) }, null,
                { text: qsTr("Remove this section"), run: () => remove("section", i) }]
        case "cut":
            return [
                { text: changes(i) ? qsTr("Change this transition…") : qsTr("Add a transition…"), run: () => t.editCut(i) },
                { text: qsTr("Use for every cut"), when: () => i > 0 && i < t.count && t.count > 2, run: () => project.setAllEntrances(t.parts[i].entrance, t.parts[i].entranceSeconds) },
                null, Object.assign(last(qsTr("Remove this transition"), () => remove("cut", i)), { when: () => changes(i) })
            ]
        case "key":
            return [
                { text: qsTr("How it moves to the next one…"), when: () => i + 1 < project.keyCount, run: () => t.editMove(i) },
                { text: qsTr("View settings"), run: () => settingsWanted("view") },
                null, last(qsTr("Remove this keyframe"), () => project.removeKeyframe(i)),
                { text: project.previewing ? qsTr("Remove all keyframes of the clip") : qsTr("Remove all keyframes of the section"), when: () => project.keyCount > 1, run: () => project.clearKeyframes() }
            ]
        case "move":
            return [
                { text: qsTr("Change this move…"), run: () => t.editMove(i) },
                { text: qsTr("Use for every move"), when: () => t.ways.length > 1, run: () => project.setAllMoves(i) }
            ]
        case "following":
            return [
                { text: qsTr("Centre the subject"), when: () => !project.subjectCentred, run: () => project.centreSubject() },
                { text: qsTr("Turn into keyframes"), run: () => project.followToKeyframes() },
                { text: qsTr("Tracking settings"), run: () => settingsWanted("track") },
                null, last(qsTr("Stop following the subject"), () => remove("following", i))
            ]
        case "speech":
            return (item.part.who ? [
                { text: qsTr("Person 1 speaks here"), when: () => item.part.who !== 1 || item.part.off, run: () => voice.give(item.part.time, 1) },
                { text: qsTr("Person 2 speaks here"), when: () => item.part.who !== 2 || item.part.off, run: () => voice.give(item.part.time, 2) },
                null
            ] : []).concat([
                { text: item.part.off ? qsTr("Turn to the speaker here again") : qsTr("Leave this speech out"), run: () => voice.toggle(item.part.time) },
                { text: qsTr("Speech settings"), run: () => settingsWanted("track") }
            ])
        case "highlight":
            return [
                { text: qsTr("Mark this moment"), run: () => highlights.show(i) },
                { text: item.moment.on ? qsTr("Leave this moment out") : qsTr("Take this moment back"), run: () => highlights.toggle(i) }
            ]
        case "chapter":
            return [
                { text: qsTr("Rename…"), run: () => t.editChapter(i) },
                { text: qsTr("Begin at the playhead"), run: () => project.setChapter(i, { start: now }) },
                null, last(qsTr("Remove this chapter"), () => remove("chapter", i)),
                { text: qsTr("Remove all chapters"), when: () => t.flags.length > 1, run: () => project.clearChapters() }
            ]
        case "title": return [{ text: qsTr("Change the words"), run: () => t.editWords(i) }, null, ...copying, ...splits, null, length, colours, ...strip(), last(qsTr("Delete"), () => project.removeTitle(i))]
        case "sound": return [...copying, ...splits, back(t.pieces[i].link), null, length, colours, ...strip(), last(qsTr("Delete"), () => project.removeMusic(i)), leave]
        case "music": return [...copying, ...splits, null, length, colours, ...strip(), last(qsTr("Delete"), () => project.removeMusic(i)), leave]
        }
        const add = project.previewing ? [] : [
            { text: qsTr("Add a title at the playhead"), when: () => project.section >= 0, run: () => project.addTitle() },
            { text: qsTr("Add music…"), when: () => project.section >= 0, run: () => t.musicWanted() },
            { text: qsTr("Begin a chapter at the playhead"), when: () => project.section >= 0, run: () => t.addChapter() }
        ]
        return [...(project.previewing ? [] : [paste, null]), keyframe, ...add, null, { text: project.previewing ? qsTr("Fit the whole clip") : qsTr("Fit the whole timeline"), when: () => !t.fitted, run: () => t.fit() }]
    }

    function fill(into, entries) {
        for (const e of entries) {
            if (!e) into.addItem(line.createObject(root))
            else if (e.items) {
                const more = drop.createObject(into, { title: e.text })
                fill(more, e.items)
                into.addMenu(more)
                if (e.when) into.itemAt(into.count - 1).enabled = Qt.binding(e.when)
            } else into.addItem(entry.createObject(root, { does: e, text: e.text, keys: e.keys ?? "" }))
        }
    }
    EditorMenu.Drop { id: menu }
    Component { id: drop; EditorMenu.Drop {} }
    Component { id: line; EditorMenu.Line {} }
    Component {
        id: entry
        EditorMenu.Entry {
            id: one
            property var does
            Rectangle { visible: !!one.does?.swatch && !one.keys; anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter } width: 28; height: 14; radius: 3; color: one.does?.swatch ?? "transparent" }
            enabled: !does?.when || does.when()
            onTriggered: { const run = does.run; menu.afterwards = () => root.soon(run) }
        }
    }
}
