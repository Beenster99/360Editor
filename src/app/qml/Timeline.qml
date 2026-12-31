import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The editing tools, and below them the ruler and one row for each part of the edit.
// Shows either the finished video, with a block for each section, or one clip on its own to choose a part of.
// Everything on the rows is placed with xOf(seconds), so further rows can join them.
Rectangle {
    id: root
    color: Theme.panel
    // A press on the timeline takes the keyboard away from the words of a title, so that Space plays again.
    readonly property real frameTime: player.fps > 0 ? 1 / player.fps : 1 / 30
    signal musicWanted()
    signal settingsWanted(string tab)
    readonly property alias objects: things
    TimelineMenu { id: things; timeline: root; onSettingsWanted: tab => root.settingsWanted(tab) }
    readonly property int headings: 132
    // So that every row shows, as long as that leaves the picture most of the window.
    readonly property real wantedHeight: Math.max(232, Math.min(51 + tall.wanted, (Window.height || 1080) * 0.42))
    readonly property int inset: 14  // room for the handles at both ends
    readonly property bool busy: player.loaded || project.mediaCount > 1

    // Each is made anew whenever it is asked for, so everything below asks for it here, once for each change.
    readonly property var parts: project.sections
    readonly property var titles: project.titles
    readonly property var pieces: project.musics
    readonly property var flags: project.chapters
    readonly property var ways: project.moves
    readonly property var spoken: voice.stretches
    // The tracks, from the top down: those for pictures and words, and below them those for sound.
    readonly property var tracks: project.tracks
    readonly property var pictureTracks: tracks.filter(t => t.kind !== TimelineMenu.Audio)
    readonly property var audioTracks: tracks.filter(t => t.kind === TimelineMenu.Audio)
    readonly property int mainTrack: tracks.find(t => t.main)?.id ?? 0
    // While a clip is looked at on its own, it lies in a strip above the tracks.
    readonly property bool apart: previewing && busy
    function laneOf(track) { return track.kind === TimelineMenu.Text ? 26 : 38 }
    function heightOf(track) {
        if (track.kind === TimelineMenu.Text || track.kind === TimelineMenu.Audio) return track.used ? laneOf(track) * track.lanes : 26
        return track.main ? 56 : !track.used ? 30 : track.kind === TimelineMenu.Video ? 56 : 44
    }
    // Where each lies, by its id.
    readonly property var places: {
        const out = {}
        for (const [list, top] of [[pictureTracks, apart ? lowerRows.y : pictureRows.y], [audioTracks, audioRows.y]]) {
            let y = rows.y + top
            for (const t of list) {
                out[t.id] = { y: y, height: heightOf(t), lane: laneOf(t), hidden: t.hidden, locked: t.locked, kind: t.kind }
                y += heightOf(t) + rows.spacing
            }
        }
        return out
    }
    readonly property var clipPlace: ({ y: rows.y + clipRow.y, height: clipRow.height, lane: 56, hidden: false, locked: false, kind: 0 })
    function placeOf(track) { return previewing ? clipPlace : places[track] ?? clipPlace }
    // Those of one kind, or of all kinds, with the nearest to this height first.
    function tracksNear(y, kind = -1) {
        const off = t => { const p = places[t.id]; return y < p.y ? p.y - y : Math.max(0, y - p.y - p.height) }
        return tracks.filter(t => kind < 0 || t.kind === kind).sort((a, b) => off(a) - off(b))
    }
    // The blocks for the clips. A clip on its own is one block: the part between its trim marks.
    readonly property var blocks: previewing
        ? [{ name: player.title, picture: "", start: project.trimStart, end: project.trimEnd, keys: project.keyTimes,
             following: project.following, followStart: project.followStart, followEnd: project.followEnd, problem: "", empty: false, number: 1 }]
        : parts
    readonly property int blockCount: !busy ? 0 : previewing ? 1 : count
    readonly property int current: previewing ? 0 : project.section
    readonly property var best: previewing ? highlights.moments.map((m, i) => Object.assign(m, { index: i })).filter(m => m.clip === project.media.find(c => c.current)?.clip) : []

    // Fitted to the window until the person zooms or trims. A trim must not change the scale under the mouse.
    property bool fitted: true
    property bool zoomed: false
    property real chosen: 1
    readonly property real fitScale: Math.max(1, view.width - 2 * inset) * (project.previewing ? 1 : 0.95) / Math.max(0.01, project.length)
    readonly property real maxScale: Math.max(fitScale, view.width / 2)
    readonly property real minScale: previewing ? fitScale : fitScale / 12  // further out, there is empty space after the video
    readonly property real scaleX: fitted ? fitScale : chosen  // pixels a second
    function xOf(t) { return inset + t * scaleX }
    function timeAt(x) { return Math.max(0, Math.min(project.length, (x - inset) / scaleX)) }
    function scrollTo(x) { view.contentX = Math.max(0, Math.min(view.contentWidth - view.width, x)) }
    function hold() { chosen = scaleX; fitted = false }
    function fit() { fitted = true; zoomed = false; view.contentX = 0 }
    // Zooms about the playhead when it is in sight, otherwise about the middle.
    function zoomBy(factor) {
        const seen = xOf(project.now) - view.contentX
        const x = seen >= 0 && seen <= view.width ? seen : view.width / 2
        const t = timeAt(view.contentX + x), scale = Math.max(minScale, Math.min(maxScale, scaleX * factor))
        // The scale that just fits is a stop on the way, in both directions.
        if (previewing ? scale <= fitScale : Math.abs(scale / fitScale - 1) < 0.001 || (scale < fitScale) !== (scaleX < fitScale * 0.999) && Math.abs(scaleX / fitScale - 1) >= 0.001) { fit(); return }
        chosen = scale
        fitted = false
        zoomed = true
        scrollTo(xOf(t) - x)
    }
    function follow() {
        const x = xOf(project.now) - view.contentX
        if (view.contentWidth > view.width && !scrub.pressed && !rulerScrub.pressed && !edges.held && (x < 0 || x > view.width - inset))
            scrollTo(xOf(project.now) - (player.playing ? inset : view.width / 2))
    }
    // Dragging a section, or something from the list of clips, to its new place. The scale stays as it is meanwhile, and there is
    // room past the end. The `thing` that comes from elsewhere is { kind: "clip", index } or { kind: "music", file }.
    QtObject {
        id: carry
        property int section: -1
        property var thing: null
        readonly property int media: thing?.kind === "clip" ? thing.index : -1
        readonly property bool on: section >= 0 || thing !== null
        property real grab: 0   // seconds from its start to the mouse
        property real seenX: 0  // the mouse, in what is in sight
        property real by: 0     // how far a section has been moved, in pixels
        property real from: 0
        property var spot: ({})
        property real sheetY: 0  // the mouse
        readonly property int track: spot.track ?? 0
        readonly property bool parting: media >= 0 && (spot.between ?? false)  // the clips make room for one from the list
        property bool glides: false  // off before it lands, or the clips would slide twice
        function begin(what, i, x) {
            root.hold()
            glides = true
            section = what === null ? i : -1
            thing = what
            from = x
            grab = what === null ? (x - root.xOf(root.parts[i].start)) / root.scaleX : 0
        }
        // On the track under the mouse, or the nearest that takes it.
        function spotFor(at, snap) {
            if (thing?.kind === "music") {
                const track = root.tracksNear(sheetY, TimelineMenu.Audio).find(t => !t.locked)
                return { at: Math.min(at, project.timelineLength), length: 0, between: true, stays: false, track: track?.id ?? 0 }
            }
            for (const t of root.tracksNear(sheetY)) {
                const spot = project.dropSpot(section, media, at, at - grab, snap, t.id)
                if (spot.at !== undefined) return spot
            }
            return {}
        }
        function aim(x, y) {
            sheetY = y
            seenX = x - view.contentX
            by = x - from
            const t = Math.max(0, (x - root.inset) / root.scaleX)
            // An empty timeline has no scale yet: there it begins at the start.
            spot = !root.previewing ? spotFor(t, 9 / root.scaleX) : project.sectionCount === 0 ? spotFor(0, 1) : {}
        }
        function drop() {
            const t = Math.max(0, (view.contentX + seenX - root.inset) / root.scaleX), snap = 9 / root.scaleX
            const i = section, what = thing, to = track
            end()
            if (what?.kind === "music") project.dropMusic(what.file, project.previewing ? 0 : t, to)
            else if (!to) return  // every track that could take it is locked
            else if (i >= 0) project.dropSection(i, t, t - grab, snap, to)
            else if (project.sectionCount > 0) project.dropMedia(what.index, t, t, snap, to)
            else {
                const added = project.dropMedia(what.index, 0, 0, snap, to)
                if (added >= 0) project.backToTimeline(added)
            }
            if (!root.zoomed) root.fit()
        }
        function end() {
            glides = false
            section = -1
            thing = null
            spot = {}
            if (!root.zoomed) root.fit()
            else root.scrollTo(view.contentX)
        }
    }
    // Close to either side, the timeline comes along.
    Timer {
        interval: 30; repeat: true
        running: carry.on && !root.previewing && (carry.seenX < 24 && view.contentX > 0 || carry.seenX > view.width - 24)
        onTriggered: {
            const x = carry.seenX
            root.scrollTo(view.contentX + (x < 24 ? -14 : 14))
            carry.aim(view.contentX + x, carry.sheetY)
        }
    }
    // For things from outside: the mouse has moved to a point of the window. False while that is not on the timeline.
    readonly property alias library: library  // what comes from the libraries: transitions for a cut, effects for a clip
    // The time under a point of the window, or -1 where the timeline is not.
    function timeAtPoint(x, y) {
        const p = tall.mapFromItem(null, x, y)
        return p.x < 0 || p.y < 0 || p.x > tall.width || p.y > tall.height ? -1 : (view.mapFromItem(null, x, y).x + view.contentX - inset) / scaleX
    }
    function carryOver(thing, x, y) {
        if (library.wants(thing)) return library.over(thing, x, y)
        const p = tall.mapFromItem(null, x, y)
        if (p.x < 0 || p.y < 0 || p.x > tall.width || p.y > tall.height || !busy) { if (carry.on) carry.end(); return false }
        if (previewing && project.sectionCount > 0) project.backToTimeline()
        const at = Math.max(0, view.mapFromItem(null, x, y).x) + view.contentX
        if (!carry.on) carry.begin(thing, -1, at)
        carry.aim(at, tall.contentY + p.y)
        return true
    }
    function letGo(put) { if (library.thing) library.drop(put); else if (carry.on) put ? carry.drop() : carry.end() }

    function speedWords(part) {
        const a = part.speed ?? 1, b = part.speedAtEnd ?? 1, name = v => Number(v.toFixed(2)) + "×"
        return a === 1 && b === 1 ? "" : " · " + (a === b ? name(a) : qsTr("%1 to %2").arg(name(a)).arg(name(b)))
    }
    readonly property int count: project.sectionCount
    // The project says that all of these changed whenever one did. Here only those that did are passed on to the many below.
    readonly property int currentKey: project.currentKey
    readonly property int title: project.title
    readonly property int music: project.music
    onMusicChanged: if (music >= 0) sight.restart()
    onTitleChanged: if (title >= 0) sight.restart()
    onCurrentChanged: if (!previewing && !player.playing) sight.restart()
    // In a low timeline, the track of what was just added or gone to could be out of sight. Waits for the rows to find their places.
    Timer {
        id: sight
        interval: 50
        onTriggered: {
            const piece = root.pieces[root.music], words = root.titles[root.title]
            if (words) root.bringIntoSight(words.track, words.lane)
            else if (piece) root.bringIntoSight(piece.track, piece.row)
            else if (root.parts[root.current]) root.bringIntoSight(root.parts[root.current].track, 0)
        }
    }
    function bringIntoSight(track, row) {
        const p = places[track], room = Math.max(0, tall.contentHeight - tall.height)
        if (!p || previewing) return
        const top = p.y + row * p.lane, height = p.kind === TimelineMenu.Text || p.kind === TimelineMenu.Audio ? p.lane : p.height
        if (top < tall.contentY + ruler.height) tall.contentY = Math.max(0, Math.min(room, top - ruler.height))
        else if (top + height > tall.contentY + tall.height) tall.contentY = Math.max(0, Math.min(room, top + height + 16 - tall.height))
    }
    // Split cuts the music or sound that is chosen, when the playhead is in it, and otherwise the section.
    readonly property bool cutsMusic: { project.now; return music >= 0 && project.canCutMusic(music, project.now) }
    readonly property bool canCut: cutsMusic || project.canSplit
    function cut() { cutsMusic ? project.cutMusic(music, project.now) : project.split() }
    readonly property real whole: project.timelineLength
    readonly property real fadeOut: project.fadeOut
    readonly property real fadeHalf: project.fadeHalf
    onCountChanged: if (!zoomed) fit()
    Connections {
        target: project
        function onPlaceChanged() { root.follow() }
    }
    readonly property bool previewing: project.previewing
    onPreviewingChanged: fit()
    readonly property string onlyClip: project.previewing ? player.title : ""
    onOnlyClipChanged: fit()

    // What a section is called on screen.
    function tintOf(part) { return Theme.labelled(part.label, part.photo ? Theme.photo : Theme.clip) }
    function nameOf(i) { return parts[i]?.empty ? qsTr("Empty space") : qsTr("Section %1").arg(parts[i]?.number ?? i + 1) }

    // How sections turn into each other: a marker at the start of each, and one at the end of the video.
    readonly property int cutCount: project.previewing || !busy || project.sectionCount === 0 ? 0 : project.sectionCount + 1
    function cutTime(cut) { return cut === count ? whole : parts[cut]?.start ?? 0 }
    function editCut(cut) {
        things.pick("cut", cut)
        change.cut = cut
        const x = view.x + xOf(cutTime(cut)) - view.contentX
        change.x = Math.max(8, Math.min(width - change.width - 8, x - change.width / 2))
        change.open()
    }
    function editNearestCut() {
        const i = project.section, part = root.parts[i]
        if (part) editCut(project.now - part.start <= part.end - project.now ? i : cutAfter(i))
    }
    // The cut at the end of a section. On the other tracks a clip has none, and its own start is the nearest.
    function cutAfter(i) { return i + 1 < project.mainCount ? i + 1 : i < project.mainCount ? count : i }
    ChangePopup { id: change; y: -height + 40; onAboutToShow: player.pause() }

    // How the view travels between two keyframes: a marker on every move.
    function editMove(index) {
        const keys = blocks[current]?.keys ?? []
        if (index < 0 || index + 1 >= keys.length) return
        move.index = index
        const x = view.x + xOf((keys[index] + keys[index + 1]) / 2) - view.contentX
        move.x = Math.max(8, Math.min(width - move.width - 8, x - move.width / 2))
        move.open()
    }
    MovePopup { id: move; y: -height + 40; onAboutToShow: player.pause() }

    // Choosing a title anew puts the keyboard in its words.
    function editWords(index) { project.title = -1; project.title = index }

    // The chapters, as flags along the top.
    function addChapter() { editChapter(project.addChapter()) }
    function editChapter(index) {
        const at = root.flags[index]
        if (!at) return
        if (project.previewing) project.backToTimeline()
        project.goTo(at.start)
        chapter.index = index
        chapter.x = Math.max(4, Math.min(root.width - chapter.width - 4, headings + xOf(at.start) - view.contentX))
        chapter.open()
    }
    ChapterPopup { id: chapter; y: -height + 40; onAboutToShow: player.pause() }

    // While the start of a section on the main track is dragged, the rest of it stays still and only closes up afterwards.
    QtObject {
        id: edges
        property bool held: false
        property real lead: 0
        readonly property bool closes: root.current < project.mainCount
        function of(block) { return held && closes && !root.previewing && block >= root.current && block < project.mainCount ? lead : 0 }
    }

    component Divider: Rectangle { implicitWidth: 1; implicitHeight: 20; color: Theme.line; Layout.leftMargin: root.width < 1060 ? 3 : 6; Layout.rightMargin: Layout.leftMargin }
    component Row: Item {
        property string heading
        property string symbol
        width: rows.width
        RowLayout {
            x: 12; width: root.headings - 12; height: parent.height
            spacing: 7
            Icon { name: symbol; color: Theme.quiet; Layout.preferredWidth: 16; Layout.preferredHeight: 16 }
            Label { text: heading; color: Theme.quiet; font.pixelSize: 12; Layout.fillWidth: true }
        }
        Rectangle { x: root.headings; width: parent.width - x; height: parent.height; color: Theme.window; radius: 3 }
    }
    // The heading of a track: what it is called, and whether it shows and can be changed. Drag it to put the track elsewhere.
    component TrackRow: Item {
        id: lane
        property var track: ({ id: 0, kind: 0, name: "", hidden: false, locked: false, lanes: 1 })
        property string symbol: ["clip", "thumbnail", "title", "music"][track.kind]
        readonly property bool aimed: mover.over === track.id || (carry.on && carry.track === track.id)
        width: rows.width; height: root.heightOf(track)
        opacity: mover.lifted === track.id ? 0.5 : 1
        Accessible.name: track.name
        MouseArea {
            id: hold
            width: root.headings - 4; height: parent.height
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            preventStealing: true
            property real pressY
            cursorShape: mover.lifted ? Qt.ClosedHandCursor : Qt.ArrowCursor
            onPressed: mouse => { root.forceActiveFocus(); pressY = mouse.y }
            onPositionChanged: mouse => {
                if (!(pressedButtons & Qt.LeftButton)) return
                if (!mover.lifted && Math.abs(mouse.y - pressY) > 6) mover.lifted = lane.track.id
                if (mover.lifted) mover.aim(mapToItem(tall.contentItem, 0, mouse.y).y)
            }
            onReleased: mouse => { if (mover.lifted) mover.drop(); else if (mouse.button === Qt.RightButton) things.openTrack(lane.track, hold, mouse.x, mouse.y) }
            onCanceled: mover.lifted = 0
            ToolTip.text: qsTr("%1. Drag it up or down to change the order, or right-click it for more").arg(lane.track.name)
            ToolTip.visible: containsMouse && !pressed
            ToolTip.delay: 900
        }
        RowLayout {
            x: 12; width: root.headings - 18; height: Math.min(parent.height, 56)
            spacing: 2
            Icon { name: lane.symbol; color: Theme.quiet; Layout.preferredWidth: 16; Layout.preferredHeight: 16; Layout.rightMargin: 5 }
            Label { text: lane.track.name; color: lane.track.hidden ? Theme.line : Theme.quiet; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
            SmallSwitch { symbol: lane.track.hidden ? "hidden" : "shown"; lit: lane.track.hidden; tip: (lane.track.hidden ? qsTr("Show %1") : qsTr("Hide %1")).arg(lane.track.name); onClicked: project.setTrackHidden(lane.track.id, !lane.track.hidden) }
            SmallSwitch { symbol: lane.track.locked ? "locked" : "unlocked"; lit: lane.track.locked; tip: (lane.track.locked ? qsTr("Unlock %1") : qsTr("Lock %1")).arg(lane.track.name); onClicked: project.setTrackLocked(lane.track.id, !lane.track.locked) }
        }
        Rectangle {
            x: root.headings; width: parent.width - x; height: parent.height; radius: 3
            color: lane.aimed ? Theme.raised : Theme.window
        }
    }
    // Pressing or dragging anywhere but on a handle or a keyframe moves the playhead.
    component Scrubber: MouseArea {
        property bool wasPlaying
        property bool plain: false  // nothing lies here that could be chosen
        onPressed: mouse => {
            root.forceActiveFocus()
            wasPlaying = player.playing
            player.pause()
            const on = plain ? null : things.find(sheet, mouse.x, mouse.y)?.thing
            project.goTo(root.timeAt(mouse.x), true)
            if (on?.kind === "section" || on?.kind === "space" || on?.kind === "following") things.pick(on.kind, on.index)
            else things.unpick()
        }
        onPositionChanged: mouse => project.goTo(root.timeAt(mouse.x), true)
        onReleased: mouse => { project.goTo(root.timeAt(mouse.x)); if (wasPlaying) player.play() }
    }
    component TrackRows: Column {
        id: some
        property var tracks: []
        width: rows.width; spacing: rows.spacing
        Repeater { model: some.tracks.length; TrackRow { required property int index; track: some.tracks[index] ?? ({ id: 0, kind: 0, name: "", hidden: false, locked: false, lanes: 1, used: false }) } }
    }
    component SmallSwitch: AbstractButton {
        id: toggle
        property string symbol
        property string tip
        property bool lit
        implicitWidth: 20; implicitHeight: 22
        Accessible.name: tip
        ToolTip.text: tip; ToolTip.visible: hovered; ToolTip.delay: 500
        contentItem: Item { Icon { anchors.centerIn: parent; width: 15; height: 15; name: toggle.symbol; color: toggle.lit ? Theme.warning : toggle.hovered || toggle.visualFocus ? Theme.text : Theme.quiet; opacity: toggle.lit || toggle.hovered || toggle.visualFocus ? 1 : 0.6 } }
    }
    // Moving things between tracks, and the tracks themselves.
    QtObject {
        id: mover
        property int over: 0    // the track that a title or sound is held over
        property int lifted: 0  // the one whose heading is dragged
        property int to: 0      // where that would go, among those of its half
        property real line: 0
        function half() { return root.audioTracks.some(t => t.id === lifted) ? root.audioTracks : root.pictureTracks }
        function aim(y) {
            const all = half().filter(t => t.id !== lifted), middle = t => root.places[t.id].y + root.places[t.id].height / 2
            to = all.filter(t => middle(t) < y).length
            const next = half()[half().findIndex(t => t.id === lifted) < to ? to + 1 : to], last = root.places[half()[half().length - 1].id]
            line = next ? root.places[next.id].y - 3 : last.y + last.height + 1
        }
        function drop() {
            const id = lifted, sound = half() === root.audioTracks || root.audioTracks.some(t => t.id === id)
            lifted = 0
            project.moveTrack(id, to + (sound ? root.pictureTracks.length : 0))
        }
    }
    component TrimHandle: Rectangle {
        id: handle
        property bool atEnd
        property string label
        readonly property var place: root.placeOf(root.parts[root.current]?.track)
        visible: root.current >= 0 && player.loaded && !carry.on && !(space && !atEnd) && !place.locked
        readonly property bool space: !root.previewing && (root.blocks[root.current]?.empty ?? false)
        x: root.xOf(root.current < 0 ? 0 : root.previewing ? (atEnd ? project.trimEnd : project.trimStart) : atEnd ? root.blocks[root.current]?.end ?? 0 : root.blocks[root.current]?.start ?? 0) + edges.of(root.current) - (atEnd ? width : 0)
        y: place.y; width: 10; height: place.height; radius: 3
        z: 3
        color: grab.pressed || grab.containsMouse ? "white" : Theme.warning
        Accessible.name: label
        Rectangle { anchors.centerIn: parent; width: 2; height: 14; radius: 1; color: "#5a3d10" }
        function show(scrubbing) { player.seek(atEnd ? project.trimEnd - root.frameTime : project.trimStart, scrubbing) }
        MouseArea {
            id: grab
            anchors { fill: parent; margins: -4 }
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.SizeHorCursor
            property real pressX
            property real before
            property real end  // of the section, on the timeline
            property real start
            onPressed: mouse => {
                player.pause()
                root.hold()
                pressX = mapToItem(sheet, mouse.x, 0).x
                end = root.blocks[root.current]?.end ?? 0
                start = root.blocks[root.current]?.start ?? 0
                before = handle.atEnd ? project.trimEnd : project.trimStart
                edges.lead = 0
                edges.held = true
            }
            onPositionChanged: mouse => {
                if (!pressed) return
                // A second on the timeline is more of the clip when it plays faster.
                // Whichever end is dragged, it is the cut after the section that moves, once the timeline has closed up.
                // On another track the end stays, and it is the start that moves.
                const pulled = (mapToItem(sheet, mouse.x, 0).x - pressX) / root.scaleX
                const by = handle.atEnd ? root.toBeat(end + pulled) - end : edges.closes ? end - root.toBeat(end - pulled) : root.toBeat(start + pulled) - start
                const to = before + by * (project.speed + project.speedAtEnd) / 2
                if (handle.atEnd) project.trimEnd = to
                else {
                    project.trimStart = to
                    edges.lead = Math.max(-(root.parts[project.section]?.start ?? 0), (project.trimStart - before) * 2 / (project.speed + project.speedAtEnd))
                }
                handle.show(true)
            }
            onReleased: { edges.held = false; handle.show(false) }
            onCanceled: edges.held = false
            ToolTip.text: handle.label
            ToolTip.visible: containsMouse && !pressed
            ToolTip.delay: 500
        }
    }

    // The beat of the music closest to this time, when something is dragged close to it.
    function toBeat(t, except = -1) { return previewing ? t : rhythm.snap(t, 7 / scaleX, except) }
    // Holds on to the playhead, the cuts and both ends when something is dragged close to them.
    function snap(t, except) {
        let best = t, off = 7 / scaleX
        for (const at of [project.now, project.timelineLength].concat(root.parts.map(s => s.start)))
            if (Math.abs(at - t) < off) { best = at; off = Math.abs(at - t) }
        return best === t ? toBeat(t, except) : best
    }
    // Something that lies on the timeline by itself: drag it to move it, or its ends to change how long it is.
    component Strip: Rectangle {
        id: strip
        property real start
        property real seconds
        property string words
        property string label
        property bool chosen
        signal picked()
        signal opened()
        signal changed(real start, real seconds)
        x: root.xOf(start); width: Math.max(12, seconds * root.scaleX - 1)
        radius: 4
        clip: true
        Accessible.name: label + " " + words
        border { width: chosen ? 2 : 0; color: Theme.accent }
        default property alias under: below.data
        property int track            // the one it is on
        property int kind: -1        // which tracks can take it
        property int row: 0          // the one in its track
        signal carried(int track)
        readonly property var place: root.placeOf(track)
        y: place.y + row * place.lane + 1 + grip.down; height: place.lane - 2
        z: grip.down ? 3 : 0
        opacity: place.hidden ? 0.35 : grip.down ? 0.8 : 1
        property int itself: -1      // which music it is, if any
        property bool titled: false  // the words along the top, with room below them
        Item { id: below; anchors.fill: parent }
        Label {
            x: Math.min(Math.max(12, view.contentX - strip.x + 8), Math.max(12, strip.width - 60)); width: Math.max(0, strip.width - x - 12); height: strip.titled ? 18 : parent.height
            verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
            text: strip.words; color: "white"; font.pixelSize: 12
        }
        MouseArea {
            id: grip
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            property int part: 0  // -1 the start, 1 the end, 0 all of it
            property real pressX
            property real from
            property real length
            property bool moving: false
            property real pressY
            property real down: 0  // how far it is held above or below its place
            function partAt(x) { const edge = Math.min(9, width / 4); return x < edge ? -1 : x > width - edge ? 1 : 0 }
            cursorShape: strip.place.locked ? Qt.ArrowCursor : (pressed ? part : partAt(mouseX)) ? Qt.SizeHorCursor : Qt.ArrowCursor
            onPressed: mouse => {
                strip.picked()
                root.forceActiveFocus()
                player.pause()
                root.hold()
                part = partAt(mouse.x)
                pressX = mapToItem(sheet, mouse.x, 0).x
                from = strip.start
                length = strip.seconds
                pressY = mapToItem(sheet, 0, mouse.y).y
                moving = false
            }
            onPositionChanged: mouse => {
                if (!pressed || strip.place.locked) return
                const by = (mapToItem(sheet, mouse.x, 0).x - pressX) / root.scaleX, y = mapToItem(sheet, 0, mouse.y).y
                if (Math.abs(by * root.scaleX) > 3) moving = true
                // Held over another track of its kind, it goes there once it is let go.
                const near = part === 0 ? root.tracksNear(y, strip.kind).find(t => !t.locked) : null
                mover.over = near && near.id !== strip.track ? near.id : 0
                down = mover.over ? y - pressY : 0
                if (!moving) return
                if (part < 0) {
                    const to = Math.max(0, Math.min(from + length - 0.2, root.snap(from + by, strip.itself)))
                    strip.changed(to, from + length - to)
                } else if (part > 0) {
                    strip.changed(from, Math.max(0.2, root.snap(from + length + by, strip.itself) - from))
                } else {
                    const begin = root.snap(from + by, strip.itself), end = root.snap(from + by + length, strip.itself) - length
                    strip.changed(Math.max(0, Math.abs(begin - from - by) > 0 ? begin : end), length)
                }
            }
            onDoubleClicked: strip.opened()
            onCanceled: { down = 0; mover.over = 0 }
            // Goes to where it shows, so that what is chosen can be seen.
            onReleased: {
                const to = mover.over
                down = 0
                mover.over = 0
                if (to) strip.carried(to)
                if (project.now < strip.start || project.now >= strip.start + strip.seconds) project.goTo(strip.start + Math.min(strip.seconds / 2, 0.6))
            }
            ToolTip.text: strip.label
            ToolTip.visible: containsMouse && !pressed
            ToolTip.delay: 700
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.rightMargin: 12
            Layout.preferredHeight: 44
            enabled: root.busy
            spacing: 2
            IconButton { symbol: "undo"; tip: qsTr("Undo"); enabled: project.canUndo; onClicked: project.undo() }
            IconButton { symbol: "redo"; tip: qsTr("Redo"); enabled: project.canRedo; onClicked: project.redo() }
            Divider {}
            IconButton { visible: !project.previewing; symbol: "razor"; checked: things.cutting; tip: things.cutting ? qsTr("Put the cut tool away") : qsTr("Cut tool: click a clip where you want to cut it"); enabled: project.section >= 0; onClicked: things.cutting = !things.cutting }
            IconButton { visible: !project.previewing; symbol: "split"; text: root.width >= 1290 ? qsTr("Split") : ""; tip: !root.cutsMusic ? qsTr("Cut this section in two at the playhead") : root.pieces[root.music]?.link ? qsTr("Cut this sound in two at the playhead") : qsTr("Cut this music in two at the playhead"); enabled: root.canCut; onClicked: root.cut() }
            IconButton { visible: !project.previewing; symbol: "remove"; text: root.width >= 1290 ? qsTr("Remove") : ""; readonly property bool other: things.words !== "" && things.kind !== "section"; tip: other ? things.words : project.inSpace ? qsTr("Close this empty space") : qsTr("Take this section off the timeline"); enabled: project.section >= 0; onClicked: other ? things.removeChosen() : project.removeSection(project.section) }
            IconButton { visible: !project.previewing; symbol: "title"; text: root.width >= 1290 ? qsTr("Title") : ""; tip: qsTr("Add a title at the playhead"); enabled: project.section >= 0; onClicked: project.addTitle() }
            IconButton { visible: !project.previewing; symbol: "music"; text: root.width >= 1370 ? qsTr("Music") : ""; tip: qsTr("Add music under the video"); enabled: project.section >= 0; onClicked: root.musicWanted() }
            IconButton { visible: !project.previewing && root.width >= 945; symbol: "gps"; text: root.width >= 1370 ? qsTr("GPS") : ""; tip: qsTr("Show speed, route and elevation from a GPS file"); enabled: project.section >= 0; onClicked: gps.open = true }
            IconButton { visible: !project.previewing && root.width >= 1400; symbol: "chapter"; text: root.width >= 1575 ? qsTr("Chapter") : ""; tip: qsTr("Begin a chapter at the playhead"); enabled: project.section >= 0; onClicked: root.addChapter() }
            Divider { visible: !project.previewing }
            IconButton { symbol: "trimStart"; text: root.width >= 1060 ? qsTr("Start here") : ""; tip: qsTr("Cut everything before the playhead"); onClicked: project.trimStartHere() }
            IconButton { symbol: "trimEnd"; text: root.width >= 1060 ? qsTr("End here") : ""; tip: qsTr("Cut everything after the playhead"); onClicked: project.trimEndHere() }
            IconButton { visible: project.trimmed; symbol: "clear"; text: root.width >= 1130 ? qsTr("Clear trim") : ""; tip: qsTr("Use the whole clip again"); onClicked: { root.hold(); project.clearTrim(); if (!root.zoomed) root.fit() } }
            Divider { visible: player.is360 }
            IconButton {
                visible: player.is360
                readonly property bool here: project.currentKey >= 0
                symbol: here ? "keyRemove" : "keyAdd"
                text: here ? qsTr("Remove keyframe") : qsTr("Add keyframe")
                tip: here ? qsTr("Forget the view at the playhead") : qsTr("Remember this view at the playhead")
                onClicked: here ? project.removeKeyframe(project.currentKey) : project.addKeyframe()
            }
            IconButton { visible: player.is360; enabled: project.keyCount > 0; symbol: "previous"; tip: qsTr("Previous keyframe"); onClicked: project.goToKeyframe(-1) }
            IconButton { visible: player.is360; enabled: project.keyCount > 0; symbol: "next"; tip: qsTr("Next keyframe"); onClicked: project.goToKeyframe(1) }
            IconButton {
                visible: player.is360
                enabled: project.moveKey >= 0
                symbol: "curve"
                text: root.width < 1230 ? "" : enabled ? move.nameOf(root.ways[project.moveKey]) : qsTr("Move")
                tip: qsTr("How the view moves to the next keyframe")
                onClicked: root.editMove(project.moveKey)
            }
            Item { Layout.fillWidth: true }
            IconButton { symbol: "zoomOut"; tip: qsTr("Show more of the timeline"); enabled: root.scaleX > root.minScale * 1.001; onClicked: root.zoomBy(1 / 1.5) }
            SlimSlider {
                Accessible.name: qsTr("Timeline zoom")
                visible: root.width >= 1520  // the buttons beside it do the same
                readonly property real range: Math.log(root.maxScale / root.minScale)
                enabled: range > 0.01
                function place() { return range > 0.01 ? Math.max(0, Math.log(root.scaleX / root.minScale) / range) : 0 }
                value: place()
                onMoved: { root.zoomBy(root.minScale * Math.exp(value * range) / root.scaleX); value = Qt.binding(place) }
                Layout.preferredWidth: 100
            }
            IconButton { symbol: "zoomIn"; tip: qsTr("Show the timeline in more detail"); enabled: root.scaleX < root.maxScale; onClicked: root.zoomBy(1.5) }
            IconButton { symbol: "fit"; tip: project.previewing ? qsTr("Fit the whole clip") : qsTr("Fit the whole timeline"); enabled: !root.fitted; onClicked: root.fit() }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        Flickable {
            id: tall
            readonly property real wanted: rows.y + rows.height + 16
            interactive: false
            contentWidth: width
            contentHeight: Math.max(height, wanted)
            ScrollBar.vertical: ScrollBar { policy: tall.contentHeight > tall.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.rightMargin: 8
            Layout.bottomMargin: 6
            clip: true
            Column {
                id: rows
                y: ruler.height
                width: parent.width
                spacing: 4
                Row { id: highlightRow; heading: qsTr("Highlights"); symbol: "highlight"; height: 22; visible: root.best.length > 0 }
                Row { id: chaptersRow; heading: qsTr("Chapters"); symbol: "chapter"; height: 22; visible: !project.previewing && root.flags.length > 0 }
                Row { id: clipRow; heading: qsTr("Preview"); symbol: "view"; height: 34; visible: root.previewing && root.busy }
                TrackRows { id: pictureRows; tracks: root.pictureTracks; visible: !root.apart }
                Row { id: cameraRow; heading: qsTr("Camera"); symbol: "view"; height: 30; visible: root.busy }
                Row { id: trackingRow; heading: qsTr("Tracking"); symbol: "track"; height: 22; visible: root.blocks.some(b => b.following) }
                Row { id: speechRow; heading: qsTr("Speech"); symbol: "speech"; height: 22; visible: root.spoken.length > 0 }
                Row {
                    id: videoRow; heading: qsTr("Timeline"); symbol: "clip"; height: 24; visible: root.apart
                    Label {
                        x: root.headings + 24; width: parent.width - x; height: parent.height; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
                        text: root.count === 0 ? qsTr("Empty so far. Drag a clip onto a track, or choose Add to timeline above the picture") : qsTr("Click a clip below to go back to the video")
                        color: Theme.quiet; font.pixelSize: 12
                    }
                }
                TrackRows { id: lowerRows; tracks: root.pictureTracks; visible: root.apart }
                TrackRows { id: audioRows; tracks: root.audioTracks }
            }
            Label { visible: !root.busy; x: root.headings + 16; y: root.places[root.mainTrack]?.y ?? 0; height: 56; verticalAlignment: Text.AlignVCenter; text: qsTr("Your clip appears here when you open it"); color: Theme.quiet }

            Flickable {
                id: view
                x: root.headings
                width: parent.width - x; height: parent.height
                visible: root.busy
                clip: true
                interactive: false
                contentWidth: Math.max(width, project.length * root.scaleX + 2 * root.inset + (project.previewing ? 0 : carry.on ? view.width : root.zoomed ? view.width / 2 : 60))
                contentHeight: height
                ScrollBar.horizontal: ScrollBar { policy: view.contentWidth > view.width + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                WheelHandler {
                    acceptedModifiers: Qt.ControlModifier
                    onWheel: event => root.zoomBy(Math.pow(1.002, event.angleDelta.y))
                }
                WheelHandler {
                    acceptedModifiers: Qt.NoModifier
                    onWheel: event => {
                        if (tall.contentHeight > tall.height + 1 && event.angleDelta.x === 0) tall.contentY = Math.max(0, Math.min(tall.contentHeight - tall.height, tall.contentY - event.angleDelta.y / 3))
                        else root.scrollTo(view.contentX - event.angleDelta.y - event.angleDelta.x)
                    }
                }
                Item {
                    id: sheet
                    width: view.contentWidth; height: view.height

                    // The ruler, which stays on top however far the rows are scrolled. Its marks are only made for the part in sight.
                    Rectangle {
                        id: ruler
                        y: tall.contentY; z: 2
                        width: parent.width; height: 28
                        color: Theme.panel
                        Scrubber { id: rulerScrub; anchors.fill: parent; plain: true }
                        readonly property real step: [0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800].find(s => s * root.scaleX >= 80) ?? 3600
                        readonly property int first: Math.floor(Math.max(0, view.contentX - root.inset) / root.scaleX / step)
                        function name(t) {
                            const m = Math.floor(t / 60 + 1e-6), s = t - m * 60
                            return m + ":" + (ruler.step < 1 ? s.toFixed(1).padStart(4, "0") : String(Math.round(s)).padStart(2, "0"))
                        }
                        Repeater {
                            model: Math.max(0, Math.ceil(view.width / (ruler.step * root.scaleX)) + 2)
                            Item {
                                required property int index
                                readonly property real time: (ruler.first + index) * ruler.step
                                visible: !root.previewing || time <= project.length
                                x: root.xOf(time); height: ruler.height
                                Rectangle { y: 16; width: 1; height: 8; color: Theme.quiet }
                                Label { x: 5; y: 5; visible: parent.x + 5 + width <= Math.min(sheet.width, view.contentX + view.width); text: ruler.name(time); color: Theme.quiet; font { pixelSize: 11; features: { "tnum": 1 } } }
                                Repeater {
                                    model: 4
                                    Rectangle { required property int index; x: (index + 1) * ruler.step * root.scaleX / 5; y: 20; width: 1; height: 4; color: Theme.line }
                                }
                            }
                        }
                    }
                    Scrubber { id: scrub; anchors.fill: parent }

                    Item {
                        id: video
                        width: parent.width; height: parent.height
                        readonly property var place: root.placeOf(root.parts[root.current]?.track)
                        readonly property var target: root.placeOf(carry.track)  // where what is dragged lands
                        // The parts of a clip that are left out.
                        Rectangle { visible: root.previewing; y: parent.place.y; x: root.xOf(0); width: root.xOf(player.duration) - x; height: parent.place.height; radius: 4; color: Theme.raised; opacity: 0.6 }
                        Repeater {
                            model: root.blockCount
                            Rectangle {
                                id: block
                                required property int index
                                readonly property var part: root.blocks[index] ?? ({ start: 0, end: 0 })
                                readonly property bool current: root.current === index
                                readonly property var thing: ({ kind: root.previewing ? "clip" : part.empty ? "space" : "section", index: index })
                                property string label: root.previewing ? "" : root.nameOf(index)
                                readonly property color paint: root.tintOf(part)
                                readonly property bool space: part.empty ?? false  // nothing between two clips
                                readonly property bool moving: carry.section === index
                                readonly property var place: root.placeOf(moving && carry.track ? carry.track : part.track)
                                y: place.y
                                property real aside: carry.parting && index < project.mainCount && part.start > carry.spot.at - 0.001 ? carry.spot.length * root.scaleX : 0
                                Behavior on aside { enabled: carry.glides; NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                x: root.xOf(part.start) + edges.of(index) + (moving ? carry.by : 0) + aside
                                width: Math.max(2, (part.end - part.start) * root.scaleX - (root.previewing ? 0 : 1)); height: place.height
                                z: moving ? 2 : 0
                                opacity: place.hidden ? 0.35 : moving ? 0.8 : 1
                                radius: 4; clip: true
                                color: space ? "transparent" : root.previewing ? Theme.looking : current ? paint : Qt.darker(paint, 1.35)
                                border { width: space ? 1 : 0; color: Theme.line }
                                Accessible.name: label + " " + (part.name ?? "")
                                Image {
                                    id: still
                                    visible: source != "" && block.width > 180
                                    x: 14; y: 6; width: 78; height: parent.height - 12
                                    source: block.part.picture ?? ""
                                    fillMode: Image.PreserveAspectCrop
                                }
                                Label {
                                    readonly property real edge: still.visible ? 102 : 18
                                    x: Math.min(Math.max(edge, view.contentX - block.x + 8), Math.max(edge, block.width - 90)); y: block.height < 40 ? 9 : block.height < 50 ? 4 : 8
                                    width: Math.max(0, block.width - x - 14)
                                    text: block.space ? qsTr("Empty") : block.part.name ?? ""; color: block.space ? Theme.quiet : Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle
                                }
                                Label {
                                    x: still.visible ? 102 : 18; y: block.height < 50 ? 22 : 28
                                    visible: !root.previewing
                                    width: Math.max(0, block.width - x - 14)
                                    text: block.part.problem ? qsTr("Can't be opened") : qsTr("%1 s").arg((block.part.end - block.part.start).toFixed(1)) + root.speedWords(block.part)
                                    color: block.part.problem ? Theme.warning : Theme.quiet; font.pixelSize: 11; elide: Text.ElideRight
                                }
                                // Clicking goes there. Dragging puts it elsewhere, once there is more than one.
                                MouseArea {
                                    anchors.fill: parent
                                    enabled: !root.previewing && root.blockCount > 1
                                    preventStealing: true
                                    cursorShape: block.moving ? Qt.ClosedHandCursor : Qt.ArrowCursor
                                    property real pressX
                                    property real pressY
                                    onPressed: mouse => { root.forceActiveFocus(); pressX = mapToItem(sheet, mouse.x, 0).x; pressY = mapToItem(sheet, 0, mouse.y).y; player.pause() }
                                    onPositionChanged: mouse => {
                                        const at = mapToItem(sheet, mouse.x, mouse.y)
                                        if (!block.moving && !block.space && !block.place.locked && Math.abs(at.x - pressX) + Math.abs(at.y - pressY) > 6) carry.begin(null, block.index, pressX)
                                        if (block.moving) carry.aim(at.x, at.y)
                                    }
                                    onReleased: mouse => {
                                        if (block.moving) return carry.drop()
                                        project.goToSection(block.index, root.timeAt(mapToItem(sheet, mouse.x, 0).x))
                                        things.pick(block.thing.kind, block.index)
                                    }
                                    onCanceled: if (block.moving) carry.end()
                                }
                            }
                        }
                        Rectangle {
                            readonly property bool picked: (things.chosen("section", root.current) || things.chosen("space", root.current))
                            visible: root.current >= 0 && carry.section !== root.current && (root.blockCount > 1 || picked)
                            readonly property var part: root.blocks[root.current] ?? ({ start: 0, end: 0 })
                            x: root.xOf(part.start) + edges.of(root.current); width: (part.end - part.start) * root.scaleX - 1; y: parent.place.y; height: parent.place.height
                            radius: 4; color: "transparent"; border { width: 2; color: picked ? "white" : Theme.accent }
                        }
                        // Where what is dragged will land: a line between two clips, or its outline where there is room.
                        Rectangle {
                            visible: carry.on && (carry.spot.between ?? false) && !carry.parting && !carry.spot.stays
                            x: root.xOf(carry.spot.at ?? 0) - 2
                            y: parent.target.y - 4; width: 4; height: parent.target.height + 8; radius: 2; color: "white"; z: 4
                        }
                        Rectangle {
                            visible: carry.on && (carry.spot.between === false || carry.parting) && !carry.spot.stays
                            x: root.xOf(carry.spot.at ?? 0); width: Math.max(4, (carry.spot.length ?? 0) * root.scaleX); y: parent.target.y; height: parent.target.height
                            radius: 4; color: "#30ffffff"; border { width: 2; color: "white" } z: 4
                        }
                        LibraryDrop { id: library; timeline: root; anchors.fill: parent; z: 6 }
                        // How long each change takes.
                        Repeater {
                            model: root.cutCount
                            Rectangle {
                                required property int index
                                readonly property bool last: index === root.count
                                readonly property real half: last ? root.fadeHalf : root.parts[index]?.half ?? 0
                                visible: half > 0 && !edges.held && !carry.on
                                x: root.xOf(root.cutTime(index) - (index === 0 ? 0 : half)); width: (index === 0 || last ? 1 : 2) * half * root.scaleX
                                readonly property var place: root.placeOf(last ? root.mainTrack : root.parts[index]?.track)
                                y: place.y; height: place.height; radius: 3
                                color: "white"; opacity: 0.22
                            }
                        }
                        TrimHandle { label: qsTr("Drag to trim the start") }
                        TrimHandle { atEnd: true; label: space ? qsTr("Drag to change how long the empty space is") : qsTr("Drag to trim the end") }
                        Repeater {
                            model: root.cutCount
                            AbstractButton {
                                id: marker
                                required property int index
                                readonly property var thing: ({ kind: "cut", index: index })
                                readonly property bool lit: hovered || things.chosen("cut", index) || (change.visible && change.cut === index)
                                readonly property int kind: index === root.count ? (root.fadeOut > 0 ? 2 : 0) : (root.parts[index]?.half ?? 0) > 0 ? root.parts[index].entrance : 0
                                readonly property string label: change.nameOf(index, qsTr("Transition from section %1 to %2"))
                                visible: !edges.held && !carry.on
                                x: root.xOf(root.cutTime(index)) - width / 2
                                readonly property var place: root.placeOf(index === root.count ? root.mainTrack : root.parts[index]?.track)
                                y: place.y + place.height - height + 3
                                z: 5
                                width: 22; height: 22
                                Accessible.name: label
                                onClicked: root.editCut(index)
                                ToolTip.text: label
                                ToolTip.visible: hovered && !change.visible
                                ToolTip.delay: 500
                                background: Rectangle {
                                    radius: 11
                                    color: marker.lit ? "white" : marker.kind ? Theme.accent : Theme.raised
                                    border { width: 1.5; color: marker.kind ? Theme.window : Theme.quiet }
                                }
                                contentItem: Item {
                                    Icon {
                                        anchors.centerIn: parent; width: 14; height: 14
                                        name: marker.kind === 0 ? "add" : marker.kind === 1 ? "dissolve" : marker.kind < 4 ? "fade" : "wipe"
                                        color: marker.lit || marker.kind ? "#0b1a2b" : Theme.text
                                    }
                                }
                            }
                        }
                    }

                    Item {
                        id: camera
                        y: rows.y + cameraRow.y; width: parent.width; height: 30
                        Label {
                            visible: player.is360 && root.blocks.every(b => b.keys.length === 0)
                            x: view.contentX + 24; height: parent.height
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("Add a keyframe to start moving the camera"); color: Theme.quiet; font.pixelSize: 12
                        }
                        Repeater {
                            model: root.blockCount
                            Item {
                                id: moves
                                required property int index
                                readonly property var part: root.blocks[index] ?? ({ keys: [], start: 0, end: 0 })
                                readonly property bool mine: root.current === index
                                // On the timeline, only what falls inside the section. A clip on its own shows them all.
                                readonly property real from: root.previewing ? 0 : part.start - 0.001
                                readonly property real to: root.previewing ? player.duration : part.end
                                // Those of other sections show where they are in sight and far enough apart to tell one from the next.
                                readonly property bool inSight: root.xOf(part.end) > view.contentX - 100 && root.xOf(part.start) < view.contentX + view.width + 100
                                readonly property int shown: mine || (inSight && (part.end - part.start) * root.scaleX > 7 * part.keys.length) ? part.keys.length : 0
                                readonly property var seen: part.keys.filter(k => k >= from && k < to && inTurn(k))
                                // Where the section at the playhead lies over or under another, only its own show.
                                readonly property var chosen: root.blocks[root.current] ?? null
                                function inTurn(t) { return mine || root.previewing || !chosen || t < chosen.start || t >= chosen.end }
                                x: edges.of(index); width: parent.width; height: parent.height
                                Rectangle {
                                    visible: moves.seen.length > 1
                                    x: root.xOf(moves.seen[0] ?? 0); width: ((moves.seen[moves.seen.length - 1] ?? 0) - (moves.seen[0] ?? 0)) * root.scaleX
                                    y: (parent.height - height) / 2; height: 2; color: Theme.quiet; opacity: moves.mine ? 1 : 0.5
                                }
                                Repeater {
                                    model: moves.mine ? root.ways.length : 0
                                    AbstractButton {
                                        id: travel
                                        required property int index
                                        readonly property var thing: ({ kind: "move", index: index })
                                        readonly property var way: root.ways[index] ?? null
                                        readonly property real from: moves.part.keys[index] ?? 0
                                        readonly property real to: moves.part.keys[index + 1] ?? 0
                                        readonly property bool lit: hovered || (move.visible && move.index === index)
                                        property string label: qsTr("Move from keyframe %1 to %2: %3").arg(index + 1).arg(index + 2).arg(move.nameOf(way))
                                        visible: from >= moves.from && to < moves.to && (to - from) * root.scaleX >= 56
                                        x: root.xOf((from + to) / 2) - width / 2; y: (parent.height - height) / 2
                                        width: 22; height: 22
                                        Accessible.name: label
                                        onClicked: root.editMove(index)
                                        ToolTip.text: label
                                        ToolTip.visible: hovered && !move.visible
                                        ToolTip.delay: 500
                                        background: Rectangle { radius: 11; color: travel.lit ? "white" : Theme.raised; border { width: 1.5; color: Theme.quiet } }
                                        contentItem: Item {
                                            CurveShape { anchors.centerIn: parent; width: 11; height: 10; way: travel.way; color: travel.lit ? "#0b1a2b" : Theme.text; thickness: 1.6 }
                                        }
                                    }
                                }
                                Repeater {
                                    model: moves.shown
                                    Item {
                                        id: key
                                        required property int index
                                        readonly property var thing: ({ kind: "key", index: index })
                                        function goHere() { moves.mine ? player.seek(project.keyTimes[index] ?? 0) : project.goToSection(moves.index, time) }
                                        readonly property real time: moves.part.keys[index] ?? 0
                                        readonly property bool current: moves.mine && root.currentKey === index
                                        visible: time >= moves.from && time < moves.to && moves.inTurn(time)
                                        x: root.xOf(time) - width / 2
                                        width: 22; height: camera.height
                                        z: current ? 1 : 0
                                        opacity: moves.mine ? 1 : 0.6
                                        property string label: qsTr("Keyframe %1").arg(index + 1)
                                        Accessible.name: label
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 13; height: 13; rotation: 45; radius: 2
                                            color: key.current ? Theme.accent : keyGrab.containsMouse ? "white" : Theme.text
                                            border { width: 2; color: Theme.window }
                                        }
                                        MouseArea {
                                            id: keyGrab
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            preventStealing: true
                                            property real from: 0
                                            property bool moving: false
                                            onPressed: mouse => {
                                                from = mapToItem(sheet, mouse.x, 0).x
                                                moving = false
                                                player.pause()
                                                key.goHere()
                                                things.pick("key", key.index)
                                            }
                                            onPositionChanged: mouse => {
                                                if (!pressed || !moves.mine) return
                                                const x = mapToItem(sheet, mouse.x, 0).x
                                                if (Math.abs(x - from) > 3) moving = true
                                                if (moving) project.moveKeyframe(key.index, project.inClip(root.toBeat(root.timeAt(x))))
                                            }
                                            onReleased: if (moving) key.goHere()
                                            ToolTip.text: qsTr("Click to go here, drag to move it in time")
                                            ToolTip.visible: containsMouse && !pressed
                                            ToolTip.delay: 700
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Repeater {
                        model: root.blockCount
                        Rectangle {
                            required property int index
                            readonly property var thing: root.previewing ? null : ({ kind: "following", index: index })
                            readonly property var part: root.blocks[index] ?? ({ following: false })
                            readonly property real from: Math.max(root.previewing ? 0 : part.start ?? 0, part.followStart ?? 0)
                            readonly property real to: Math.min(root.previewing ? player.duration : part.end ?? 0, part.followEnd ?? 0)
                            readonly property var chosen: root.blocks[root.current] ?? null
                            visible: part.following && to > from && (root.current === index || !chosen || to <= chosen.start || from >= chosen.end)
                            x: root.xOf(from) + edges.of(index); width: Math.max(4, (to - from) * root.scaleX)
                            y: camera.y + camera.height + 4; height: 22; radius: 4
                            color: Theme.follow
                            border { width: things.chosen("following", index) ? 2 : 0; color: "white" }
                            opacity: root.current === index ? 1 : 0.6
                            clip: true
                            property string label: qsTr("The view follows the subject here")
                            Accessible.name: label
                            Label { x: 10; height: parent.height; verticalAlignment: Text.AlignVCenter; text: qsTr("Follows the subject"); color: "white"; font.pixelSize: 11 }
                        }
                    }

                    Repeater {
                        model: root.best.length
                        AbstractButton {
                            id: star
                            required property int index
                            readonly property var moment: root.best[index] ?? ({ start: 0, end: 0, why: "", on: false, index: -1 })
                            readonly property var thing: ({ kind: "highlight", index: moment.index })
                            property string label: qsTr("%1. Click to mark this moment").arg(moment.why)
                            x: root.xOf(moment.start); width: Math.max(6, (moment.end - moment.start) * root.scaleX)
                            y: rows.y + highlightRow.y; height: 22
                            opacity: moment.on ? 1 : 0.5
                            Accessible.name: label
                            onClicked: highlights.show(moment.index)
                            ToolTip.text: label
                            ToolTip.visible: hovered
                            ToolTip.delay: 500
                            background: Rectangle { radius: 4; color: star.hovered ? Qt.lighter(Theme.highlight, 1.2) : Theme.highlight }
                        }
                    }
                    SpeakerMenu { id: whoSpeaks }
                    Repeater {
                        model: root.spoken.length
                        AbstractButton {
                            id: speech
                            required property int index
                            readonly property var part: root.spoken[index] ?? ({ start: 0, end: 0, section: -1, time: 0, who: 0, off: false, mine: false })
                            readonly property color tint: part.who === 2 ? Theme.speech2 : Theme.speech
                            property string label: !part.mine ? qsTr("Speech. Click to go here") : part.who && !part.off ? qsTr("Person %1 speaks. Click to change that").arg(part.who) : part.off ? qsTr("Left out. Click to turn to the speaker here again") : qsTr("Speech. Click to leave it out")
                            readonly property var thing: ({ kind: "speech", index: index })
                            x: root.xOf(part.start) + edges.of(part.section); width: Math.max(4, (part.end - part.start) * root.scaleX)
                            y: rows.y + speechRow.y; height: 22
                            opacity: part.mine || root.previewing ? 1 : 0.6
                            Accessible.name: label
                            onClicked: !part.mine ? project.goTo(part.start) : part.who ? whoSpeaks.ask(speech, part) : voice.toggle(part.time)
                            ToolTip.text: label
                            ToolTip.visible: hovered
                            ToolTip.delay: 500
                            background: Rectangle {
                                radius: 4
                                color: speech.part.off ? "transparent" : speech.hovered ? Qt.lighter(speech.tint, 1.2) : speech.tint
                                border { width: speech.part.off ? 1 : 0; color: speech.tint }
                                Label { anchors.centerIn: parent; visible: speech.part.who > 0 && speech.width > 12; text: speech.part.who; color: "white"; font.pixelSize: 11 }
                            }
                        }
                    }
                    Repeater {
                        model: chaptersRow.visible ? root.flags.length : 0
                        Rectangle {
                            id: flag
                            required property int index
                            readonly property var part: root.flags[index] ?? ({ start: 0, seconds: 1, name: "" })
                            readonly property var thing: ({ kind: "chapter", index: index })
                            property string label: qsTr("Chapter %1").arg(index + 1)
                            x: root.xOf(part.start); y: rows.y + chaptersRow.y + 1
                            width: Math.max(6, part.seconds * root.scaleX - 2); height: 20; radius: 3
                            color: chapterArea.containsMouse || (chapter.visible && chapter.index === index) ? Theme.line : Theme.raised
                            clip: true
                            border { width: things.chosen("chapter", index) ? 1 : 0; color: "white" }
                            Accessible.name: label + " " + part.name
                            Rectangle { width: 3; height: parent.height; color: Theme.accent }
                            Label {
                                x: 10; width: parent.width - 14; height: parent.height
                                verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
                                text: flag.part.name || qsTr("No name yet"); color: flag.part.name ? Theme.text : Theme.warning; font.pixelSize: 11
                            }
                            // Drag it to move where the chapter begins, or click it to change it.
                            MouseArea {
                                id: chapterArea
                                anchors.fill: parent
                                hoverEnabled: true
                                preventStealing: true
                                property real pressX
                                property real from
                                property bool moving: false
                                cursorShape: moving ? Qt.SizeHorCursor : Qt.PointingHandCursor
                                onPressed: mouse => { player.pause(); root.hold(); pressX = mapToItem(sheet, mouse.x, 0).x; from = flag.part.start; moving = false }
                                onPositionChanged: mouse => {
                                    if (!pressed) return
                                    const by = (mapToItem(sheet, mouse.x, 0).x - pressX) / root.scaleX
                                    if (Math.abs(by * root.scaleX) > 3) moving = true
                                    if (moving) project.setChapter(flag.index, { start: root.snap(from + by) })
                                }
                                onReleased: { if (!moving) root.editChapter(flag.index); things.pick("chapter", flag.index); moving = false }
                                onCanceled: moving = false
                                ToolTip.text: flag.part.name || flag.label
                                ToolTip.visible: containsMouse && !pressed
                                ToolTip.delay: 700
                            }
                        }
                    }
                    Repeater {
                        model: root.previewing ? 0 : root.titles.length
                        Strip {
                            required property int index
                            readonly property var title: root.titles[index] ?? ({ start: 0, seconds: 1, text: "", lane: 0, track: 0 })
                            track: title.track; row: title.lane; kind: TimelineMenu.Text
                            onCarried: to => project.setTitle(index, { track: to })
                            start: title.start; seconds: title.seconds
                            words: title.text.replace(/\s+/g, " ")
                            readonly property var thing: ({ kind: "title", index: index })
                            label: qsTr("Title %1").arg(index + 1)
                            color: Theme.labelled(title.label, Theme.title)
                            chosen: root.title === index
                            onPicked: project.title = index
                            onOpened: root.editWords(index)
                            onChanged: (start, seconds) => project.setTitle(index, { start: start, seconds: seconds })
                        }
                    }

                    Repeater {
                        model: root.previewing ? 0 : root.pieces.length
                        Strip {
                            id: tune
                            required property int index
                            readonly property var piece: root.pieces[index] ?? ({ start: 0, seconds: 1, from: 0, low: 0, name: "", volume: 1, problem: "", reading: false, link: 0, row: 0, track: 0 })
                            readonly property bool ofClip: piece.link > 0  // split from its picture
                            track: piece.track; row: piece.row; kind: TimelineMenu.Audio
                            onCarried: to => project.setMusic(index, { track: to })
                            start: piece.start; seconds: piece.seconds
                            words: piece.problem ? qsTr("%1: can't be opened").arg(piece.name) : piece.reading ? qsTr("Reading %1…").arg(piece.name) : piece.name
                            readonly property var thing: ({ kind: ofClip ? "sound" : "music", index: index })
                            label: ofClip ? qsTr("Sound %1").arg(root.pieces.slice(0, index + 1).filter(p => p.link > 0).length) : qsTr("Music %1").arg(piece.row + 1)
                            color: piece.problem ? Theme.raised : Theme.labelled(piece.label, ofClip ? Theme.sound : Theme.music)
                            titled: true
                            itself: index
                            chosen: root.music === index
                            onPicked: project.music = index
                            onChanged: (start, seconds) => {
                                // The start can't be drawn out past the beginning of the file, and the end not past its end.
                                if (Math.abs(seconds - piece.seconds) < 1e-6) project.setMusic(index, { start: start })
                                else if (Math.abs(start - piece.start) < 1e-6) project.setMusic(index, { seconds: seconds })
                                else {
                                    const to = Math.max(start, piece.start - piece.from + piece.low)
                                    project.setMusic(index, { start: to, from: piece.from + to - piece.start, seconds: start + seconds - to })
                                }
                            }
                            // Its beats, and a taller mark where a bar begins.
                            Canvas {
                                readonly property real hidden: Math.max(0, view.contentX - tune.x)
                                readonly property var beats: rhythm.beats[tune.index] ?? ({ times: [], bars: [] })
                                readonly property real scaleX: root.scaleX
                                readonly property real start: tune.start
                                x: hidden; z: 1; height: 36
                                width: Math.max(1, Math.min(tune.width - hidden, view.width))
                                visible: beats.times.length > 1
                                onBeatsChanged: requestPaint()
                                onScaleXChanged: requestPaint()
                                onStartChanged: requestPaint()
                                onHiddenChanged: requestPaint()
                                onWidthChanged: requestPaint()
                                onPaint: {
                                    const c = getContext("2d"), times = beats.times, bars = beats.bars
                                    c.clearRect(0, 0, width, height)
                                    if (times.length < 2) return
                                    // Too close together to tell apart, only the bars show.
                                    const all = (times[times.length - 1] - times[0]) / (times.length - 1) * scaleX >= 5
                                    c.fillStyle = Theme.beat
                                    for (let i = 0; i < times.length; ++i) {
                                        const x = (times[i] - start) * scaleX - hidden
                                        if (x < 0 || x > width || !(all || bars[i])) continue
                                        if (bars[i]) c.fillRect(Math.round(x) - 1, 16, 2, 20)
                                        else c.fillRect(Math.round(x), 26, 1, 10)
                                    }
                                }
                            }
                            // How loud it is, for the part in sight.
                            Canvas {
                                readonly property real hidden: Math.max(0, view.contentX - tune.x)
                                readonly property var piece: tune.piece
                                readonly property real scaleX: root.scaleX
                                x: hidden; y: 17; height: 17
                                width: Math.max(1, Math.min(tune.width - hidden, view.width))
                                onPieceChanged: requestPaint()
                                onScaleXChanged: requestPaint()
                                onHiddenChanged: requestPaint()
                                onWidthChanged: requestPaint()
                                onPaint: {
                                    const c = getContext("2d"), n = Math.floor(width / 3)
                                    c.clearRect(0, 0, width, height)
                                    if (n < 1 || tune.piece.reading) return
                                    const from = piece.from + hidden / scaleX
                                    const peaks = project.musicPeaks(tune.index, from, from + n * 3 / scaleX, n)
                                    c.fillStyle = Qt.rgba(1, 1, 1, 0.55)
                                    for (let i = 0; i < peaks.length; ++i) {
                                        const h = Math.max(1, Math.min(1, peaks[i] * piece.volume) * height)
                                        c.fillRect(i * 3, height - h, 2, h)
                                    }
                                }
                            }
                        }
                    }

                    // The cut tool: over everything below the ruler while it is chosen. A line shows where a click would cut.
                    MouseArea {
                        id: blade
                        property var on: null     // what lies under the mouse and can be cut there
                        property real at: 0
                        property string label: on ? qsTr("Click to cut here") : ""
                        visible: things.cutting && !carry.on
                        y: tall.contentY + ruler.height; width: parent.width; height: parent.height - y
                        z: 4
                        hoverEnabled: true
                        cursorShape: on ? Qt.SplitHCursor : Qt.ArrowCursor
                        function aim(x, y) {
                            const item = things.find(sheet, x, y + blade.y), what = things.nameFor(item?.thing)
                            let t = Math.max(0, (x - root.inset) / root.scaleX)
                            if (Math.abs(root.snap(t) - project.now) < 1e-6) t = project.now  // holds on to the playhead
                            on = what && project.canCutAt(what, item.thing.index, t) ? { what: what, index: item.thing.index, y: item.mapToItem(blade, 0, 0).y, height: item.height } : null
                            at = t
                        }
                        onPositionChanged: mouse => aim(mouse.x, mouse.y)
                        onExited: on = null
                        onPressed: mouse => { root.forceActiveFocus(); player.pause(); aim(mouse.x, mouse.y) }
                        onReleased: mouse => {
                            aim(mouse.x, mouse.y)
                            if (!on) return
                            root.hold()
                            const cut = on
                            on = null
                            project.cutAt(cut.what, cut.index, at)
                        }
                        Rectangle { visible: blade.on !== null; x: root.xOf(blade.at) - 1; y: (blade.on?.y ?? 0) - 2; width: 2; height: (blade.on?.height ?? 0) + 4; color: "white" }
                    }

                    Item {
                        id: playhead
                        x: root.xOf(project.now) + edges.of(root.current); y: tall.contentY
                        height: (root.apart ? rows.y + videoRow.y : parent.height) - y
                        z: 2
                        Rectangle { x: -1; y: 8; width: 2; height: parent.height; color: Theme.playhead }
                        Rectangle { x: -6; y: 2; width: 12; height: 12; radius: 3; color: Theme.playhead }
                        Rectangle { x: -4; y: 9; width: 8; height: 8; rotation: 45; color: Theme.playhead }
                    }
                }
            }

            // While a clip is looked at on its own: the tracks with the video so far, always whole. A click goes back to it.
            Item {
                id: soFar
                visible: root.previewing
                x: root.headings + root.inset; width: view.width - 2 * root.inset; height: parent.height
                readonly property real scaleX: width / Math.max(0.01, project.timelineLength)
                component Used: Rectangle {
                    property real start
                    property real seconds
                    property int track
                    property int row: 0
                    property string words
                    readonly property var place: root.places[track] ?? root.clipPlace
                    readonly property bool flat: place.kind === TimelineMenu.Text || place.kind === TimelineMenu.Audio
                    x: start * soFar.scaleX; width: Math.max(2, seconds * soFar.scaleX - 2)
                    y: place.y + row * place.lane + 1; height: (flat ? place.lane : place.height) - 2; radius: 3
                    opacity: place.hidden ? 0.35 : 0.75
                    clip: true
                    Label { x: 8; width: parent.width - 12; height: parent.height; verticalAlignment: Text.AlignVCenter; elide: Text.ElideMiddle; text: parent.words; color: Theme.text; font.pixelSize: 11 }
                }
                Repeater {
                    model: root.previewing ? root.count : 0
                    Used {
                        required property int index
                        readonly property var part: root.parts[index] ?? ({ start: 0, end: 0, track: 0 })
                        readonly property var thing: ({ kind: "used", index: index })
                        visible: !(part.empty ?? false)
                        property string label: qsTr("Go to section %1").arg(part.number ?? index + 1)
                        Accessible.name: label
                        start: part.start; seconds: part.end - part.start; track: part.track; words: part.name ?? ""
                        color: over.containsMouse ? Qt.lighter(root.tintOf(part), 1.3) : root.tintOf(part)
                        MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; onClicked: project.backToTimeline(parent.index); ToolTip.text: parent.label; ToolTip.visible: containsMouse; ToolTip.delay: 500 }
                    }
                }
                Repeater {
                    model: root.previewing ? root.titles.length : 0
                    Used {
                        required property int index
                        readonly property var part: root.titles[index] ?? ({ start: 0, seconds: 0, track: 0, lane: 0, text: "" })
                        start: part.start; seconds: part.seconds; track: part.track; row: part.lane; words: part.text.replace(/\s+/g, " "); color: Theme.labelled(part.label, Theme.title)
                    }
                }
                Repeater {
                    model: root.previewing ? root.pieces.length : 0
                    Used {
                        required property int index
                        readonly property var part: root.pieces[index] ?? ({ start: 0, seconds: 0, track: 0, row: 0, name: "", link: 0 })
                        start: part.start; seconds: part.seconds; track: part.track; row: part.row; words: part.name; color: Theme.labelled(part.label, part.link ? Theme.sound : Theme.music)
                    }
                }
                Rectangle {
                    readonly property var place: root.places[carry.track] ?? root.clipPlace
                    visible: carry.on && carry.track > 0
                    y: place.y; width: parent.width; height: place.height; radius: 4; color: "transparent"; border { width: 2; color: "white" }
                }
            }
            // Where a track would go when its heading is let go.
            Rectangle { visible: mover.lifted > 0; y: mover.line; width: parent.width; height: 2; color: "white" }
            Rectangle { y: tall.contentY; width: root.headings; height: ruler.height; color: Theme.panel }
            AbstractButton {
                id: adder
                x: 8; y: tall.contentY + 2; width: root.headings - 14; height: 24
                Accessible.name: text
                text: qsTr("Add track")
                onClicked: things.openAdd(adder, 0, height)
                ToolTip.text: qsTr("Add a track for video, photos, text or sound"); ToolTip.visible: hovered; ToolTip.delay: 500
                background: Rectangle { radius: 5; color: adder.hovered || adder.visualFocus ? Theme.raised : "transparent" }
                contentItem: RowLayout {
                    spacing: 6
                    Icon { name: "add"; color: Theme.quiet; Layout.leftMargin: 4; Layout.preferredWidth: 15; Layout.preferredHeight: 15 }
                    Label { text: adder.text; color: Theme.quiet; font.pixelSize: 12; Layout.fillWidth: true }
                }
            }
            // Over everything, for the right button only: what can be done with whatever lies here.
            MouseArea {
                x: root.headings; width: parent.width - x; height: parent.height
                enabled: root.busy
                acceptedButtons: Qt.RightButton
                onPressed: root.forceActiveFocus()
                onClicked: mouse => mouse.y < tall.contentY + ruler.height ? things.show(things.entriesOf("", -1, null), this, mouse.x, mouse.y) : things.open(tall.contentItem, x + mouse.x, mouse.y, root.timeAt(mouse.x + view.contentX))
            }
        }
    }
    // Why nothing happened, or why what is on screen is not what plays.
    Connections {
        target: project
        function onRefused(track) { note.words = qsTr("%1 is locked. Click its lock to change what is on it").arg(track); note.away.restart() }
    }
    Rectangle {
        id: note
        property string words
        readonly property Timer away: Timer { interval: 4000; onTriggered: note.words = "" }
        readonly property string shown: words || (project.covered && root.busy ? qsTr("Not in the video at this moment: its track is hidden, or a higher track covers it") : "")
        visible: shown !== ""
        anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom; bottomMargin: 16 }
        width: Math.min(parent.width - 48, said.implicitWidth + 24); height: 30; radius: 6
        color: Theme.raised
        border { width: 1; color: words ? Theme.warning : Theme.line }
        Accessible.name: shown
        Label { id: said; x: 12; width: parent.width - 24; height: parent.height; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight; text: note.shown; color: Theme.text; font.pixelSize: 12 }
    }
}
