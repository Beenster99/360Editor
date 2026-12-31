import QtQuick
import "."

// Something from a library over the timeline: which cut or clip it would land on, and what happens when it does.
// Lies over the rows, and shows the place there.
Item {
    id: root
    required property var timeline
    property var thing: null  // { kind: "transition", blend, ends, seconds }, { kind: "effect", id, amount } or { kind: "look", id }
    property int at: -1       // the cut or the section
    readonly property bool forCut: thing?.kind === "transition"
    readonly property var parts: timeline.parts.slice(0, project.mainCount)  // the clips of the main track, which come first

    function cutTime(cut) { return cut === parts.length ? timeline.whole : parts[cut]?.start ?? 0 }

    function wants(what) { return ["transition", "effect", "look"].includes(what?.kind) }
    // Between two pictures; the start and the end of the video, and the edges of empty space, only for what `ends` allows.
    function allowed(cut, ends) {
        const n = parts.length
        if (cut < 0 || cut > n || n === 0) return false
        const between = cut > 0 && cut < n && !parts[cut].empty && !parts[cut - 1].empty
        return between || (ends && (cut === n ? !parts[n - 1].empty : !parts[cut].empty))
    }
    function nearestCut(t, ends) {
        if (project.previewing) return -1
        let best = -1, least = Infinity
        for (let i = 0; i <= parts.length; ++i) {
            const away = Math.abs(cutTime(i) - t)
            // A cut between two clips goes before the ends.
            if (allowed(i, false) && away < least) { best = i; least = away }
        }
        if (best < 0 && ends) for (let i = 0; i <= parts.length; ++i) {
            const away = Math.abs(cutTime(i) - t)
            if (allowed(i, true) && away < least) { best = i; least = away }
        }
        return best
    }
    function kindAt(cut) { return cut === parts.length ? (timeline.fadeOut > 0 ? 2 : 0) : parts[cut]?.entrance ?? 0 }
    function secondsAt(cut) { return cut === parts.length ? timeline.fadeOut : parts[cut]?.entranceSeconds ?? 1 }
    function putTransition(cut, blend, seconds) {
        if (cut === parts.length) project.fadeOut = blend ? seconds : 0
        else project.setEntrance(cut, blend, seconds)
    }

    // As Timeline.carryOver and letGo, for these things.
    function over(what, x, y) {
        thing = what
        const t = timeline.timeAtPoint(x, y)
        if (t < 0 || project.previewing) at = -1
        else if (forCut) {
            at = -1
            for (let i = 0, least = Infinity; i <= parts.length; ++i) {
                const away = Math.abs(cutTime(i) - t)
                if (allowed(i, what.ends) && away < least) { at = i; least = away }
            }
        } else {
            // The clip on the row there, on any track.
            const down = root.mapFromItem(null, x, y).y
            at = timeline.parts.findIndex(p => {
                const place = timeline.placeOf(p.track)
                return t >= p.start && t < p.end && !p.empty && !place.locked && down >= place.y && down < place.y + place.height
            })
        }
        return at >= 0
    }
    function drop(put) {
        const what = thing, where = at
        thing = null
        at = -1
        if (!put || where < 0) return
        if (what.kind === "transition") { putTransition(where, what.blend, what.seconds); return }
        const part = timeline.parts[where]
        player.pause()
        if (project.section !== where) project.goToSection(where, Math.min(part.start + 0.05, (part.start + part.end) / 2))
        if (what.kind === "effect") project.setSetting("effect." + what.id, what.amount)
        else colors.set("filter", what.id)
    }

    Rectangle {
        visible: root.at >= 0 && root.forCut
        x: root.timeline.xOf(root.cutTime(root.at)) - 14; y: row.y - 4
        readonly property var row: root.timeline.placeOf(root.timeline.mainTrack)
        width: 28; height: row.height + 8; radius: 5
        color: "#604c9ffe"; border { width: 2; color: "white" }
    }
    Rectangle {
        readonly property var part: root.timeline.parts[root.at] ?? null
        visible: part !== null && !root.forCut
        x: part ? root.timeline.xOf(part.start) : 0; width: part ? (part.end - part.start) * root.timeline.scaleX : 0
        readonly property var row: root.timeline.placeOf(part?.track ?? root.timeline.mainTrack)
        y: row.y; height: row.height
        radius: 4; color: "#504c9ffe"; border { width: 2; color: "white" }
    }
}
