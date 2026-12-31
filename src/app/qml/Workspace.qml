import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "."

// Arranges the window. The picture and the timeline stay in the middle, one above the other. Round them are four places for panels: left and
// right of the picture ("left", "right") and of the timeline ("lowerLeft", "lowerRight"). Panels in the same place are tabs. The person drags a
// tab to another place or out of the window, drags the edges, and folds a side to a strip of buttons.
// Panels are never made anew: they get another rectangle, or another window. All that the person chose is in `layout`, plain values that
// are kept as JSON. `boxes` works out from it where everything goes.
Item {
    id: root
    property Item picture
    property Item timeline
    default property list<DockPanel> panels
    property string keeps: "settings"  // in a narrow window the other side folds, not the one with this panel
    readonly property var places: ["left", "right", "lowerLeft", "lowerRight"]
    readonly property int strip: 44
    readonly property int gap: 6    // between two parts, where the mouse takes hold
    readonly property int bar: 38   // the tabs

    // ---- What the person chose

    // Ready-made ones, by name. Whatever one leaves out is as in `usual`.
    readonly property var usual: ({
        order: { left: ["media", "transitions", "effects"], right: ["settings"], lowerLeft: [], lowerRight: [] },  // every panel, wherever it shows
        front: {}, folded: {}, hidden: [], floating: {}, tall: {},
        size: { left: 304, right: 326, lowerLeft: 304, lowerRight: 326, lower: 0 }  // 0: as high as the timeline likes
    })
    readonly property var ready: [
        { name: qsTr("Standard"), state: {} },
        { name: qsTr("Big picture"), state: { folded: { left: true, right: true } } },
        { name: qsTr("Tall panels"), state: { tall: { left: true, right: true } } },
        { name: qsTr("Panels beside the timeline"), state: { order: { left: ["media"], right: ["settings"], lowerLeft: ["transitions", "effects"], lowerRight: [] } } }
    ]
    property var layout: sound(null)
    property var own: []  // the person's own: { name, state }

    // Whatever was kept by another version, made whole: every panel is in one place.
    function sound(from) {
        const s = JSON.parse(JSON.stringify(usual)), f = from && typeof from === "object" ? from : {}
        const names = Array.from(panels, p => p.name)
        const known = v => Array.isArray(v) ? v.filter((n, i) => names.includes(n) && v.indexOf(n) === i) : []
        if (f.order && typeof f.order === "object") {
            const seen = []
            for (const p of places) s.order[p] = known(f.order[p]).filter(n => !seen.includes(n) && seen.push(n))
            // A panel that is new since then goes where it usually is.
            for (const p of places) for (const n of usual.order[p]) if (names.includes(n) && !seen.includes(n)) { s.order[p].push(n); seen.push(n) }
        }
        s.hidden = known(f.hidden)
        for (const p of places) {
            if (typeof f.front?.[p] === "string") s.front[p] = f.front[p]
            if (f.folded?.[p] === true) s.folded[p] = true
        }
        for (const p of ["left", "right"]) if (f.tall?.[p] === true) s.tall[p] = true
        for (const k in s.size) if (Number.isFinite(f.size?.[k])) s.size[k] = Math.max(0, Math.min(4000, f.size[k]))
        for (const n of names) {
            const w = f.floating?.[n]
            if (w && [w.x, w.y, w.width, w.height].every(Number.isFinite)) s.floating[n] = w
        }
        return s
    }
    function change(how) {
        const s = JSON.parse(JSON.stringify(layout))
        how(s)
        layout = s
        keeping.restart()
    }
    function keep() { appSettings.keepPanels(JSON.stringify(layout), JSON.stringify(own)) }
    function read(text) { try { return JSON.parse(text) } catch (e) { return null } }
    Timer { id: keeping; interval: 400; onTriggered: root.keep() }
    Component.onDestruction: if (keeping.running) keep()
    Component.onCompleted: {
        layout = sound(read(appSettings.panels))
        const all = read(appSettings.panelLayouts)
        own = Array.isArray(all) ? all.filter(l => typeof l?.name === "string" && l.name).map(l => ({ name: l.name, state: sound(l.state) })) : []
        begun = true  // makes the windows
        for (const p of panels) p.parent = Qt.binding(() => root.floats(p) ? (windows.objectAt(root.indexOf(p.name))?.room ?? body) : body)
    }
    property bool begun: false

    function use(one) { over = ""; layout = sound(one.state); keep() }
    function same(one) { return JSON.stringify(sound(one.state)) === JSON.stringify(layout) }
    function save(name) {
        own = own.filter(l => l.name !== name).concat([{ name: name, state: JSON.parse(JSON.stringify(layout)) }])
        keep()
    }
    function forget(name) { own = own.filter(l => l.name !== name); keep() }

    // ---- Panels

    function indexOf(name) { return Array.from(panels).findIndex(p => p.name === name) }
    function panel(name) { return panels[indexOf(name)] ?? null }
    function placeOf(name) { return places.find(p => layout.order[p].includes(name)) ?? "left" }
    function floats(p) { return layout.floating[p.name] !== undefined && !layout.hidden.includes(p.name) }
    function hidden(name) { return layout.hidden.includes(name) }
    // Those that show in a place, in order, and the one in front.
    function shownIn(place) {
        return layout.order[place].filter(n => !layout.hidden.includes(n) && layout.floating[n] === undefined && (panel(n)?.available ?? false))
    }
    function frontOf(place) { const all = shownIn(place); return all.includes(layout.front[place]) ? layout.front[place] : all[0] ?? "" }

    // Brings a panel in sight, wherever it is.
    function show(name) {
        const place = placeOf(name)
        const p = panel(name)
        if (p && floats(p)) { windows.objectAt(indexOf(name))?.raise(); return }
        if (hidden(name) || frontOf(place) !== name || layout.folded[place])
            change(s => { s.hidden = s.hidden.filter(n => n !== name); s.front[place] = name; delete s.folded[place] })
        if (boxes[place]?.folded) over = place
    }
    // Only turns to its tab: a side that was folded stays so.
    function turnTo(name) { const place = placeOf(name); if (shownIn(place).includes(name) && frontOf(place) !== name) change(s => { s.front[place] = name }) }
    function hide(name) { change(s => { s.hidden = s.hidden.filter(n => n !== name).concat([name]) }) }
    function move(name, place, at) {
        change(s => {
            for (const p of places) s.order[p] = s.order[p].filter(n => n !== name)
            // `at` counts those in sight.
            const next = shownIn(place).filter(n => n !== name)[at ?? 99], i = s.order[place].indexOf(next)
            s.order[place].splice(i < 0 ? s.order[place].length : i, 0, name)
            s.front[place] = name
            delete s.folded[place]
            delete s.floating[name]
            s.hidden = s.hidden.filter(n => n !== name)
        })
        if (boxes[place]?.folded) over = place
    }
    // `x` and `y` are on the screen.
    function undock(name, x, y) {
        const p = panel(name), wide = Math.max(p.least + 40, p.width > 60 ? p.width : 320), high = Math.max(420, Math.min(700, p.height))
        change(s => { s.floating[name] = { x: x, y: y, width: wide, height: high }; s.hidden = s.hidden.filter(n => n !== name) })
    }
    function putBack(name) { over = ""; change(s => { delete s.floating[name]; s.front[placeOf(name)] = name; delete s.folded[placeOf(name)] }) }
    function fold(place, on) { over = ""; change(s => { if (on) s.folded[place] = true; else delete s.folded[place] }) }

    // A side reaches down beside the timeline too, or no longer. Its lower place has to be empty for that.
    function stretch(place) {
        const lower = place === "left" ? "lowerLeft" : "lowerRight"
        change(s => {
            if (s.tall[place]) { delete s.tall[place]; return }
            s.tall[place] = true
            s.order[place] = s.order[place].concat(s.order[lower])
            s.order[lower] = []
        })
    }

    // ---- Where everything goes

    // A folded side can open over the picture for a moment, until something is chosen in it. Not kept.
    property string over: ""
    readonly property bool narrow: width < 1180
    onNarrowChanged: over = ""
    function done(name) { if (over === placeOf(name)) over = "" }

    readonly property var boxes: arrange(layout, width, height, narrow, Array.from(panels, p => p.available))
    function arrange(s, w, h) {
        const out = {}
        const least = p => Math.max(...shownIn(p).map(n => panel(n).least))
        const high = Math.round(Math.max(140, Math.min(h - 260 - gap, s.size.lower || (timeline?.wantedHeight ?? 232)))), top = h - high - gap
        // One row: the two sides, and what is left between them.
        const row = (l, r, y, rowHigh, middle) => {
            const there = [l, r].filter(p => shownIn(p).length > 0), wide = {}, folded = {}
            const stays = narrow ? there.find(p => shownIn(p).includes(keeps)) ?? "" : ""
            for (const p of there) {
                folded[p] = s.folded[p] === true || (narrow && p !== stays)
                wide[p] = folded[p] ? strip : Math.max(least(p), s.size[p])
            }
            // The middle needs its room. What is too much comes off the sides, but none gets narrower than it can be.
            let much = there.reduce((sum, p) => sum + wide[p] + gap, 0) + middle - w
            for (const p of there) if (much > 0 && !folded[p]) { const less = Math.min(much, wide[p] - least(p)); wide[p] -= less; much -= less }
            for (const p of there) if (much > 0 && !folded[p]) { much -= wide[p] - strip; wide[p] = strip; folded[p] = true }
            for (const p of there) out[p] = { x: p === l ? 0 : w - wide[p], y: y, width: wide[p], height: rowHigh, folded: folded[p], opened: Math.max(least(p), s.size[p]) }
        }
        row("left", "right", 0, top, 400)
        row("lowerLeft", "lowerRight", top + gap, high, 460)
        const tallLeft = out.left && s.tall.left && !out.lowerLeft, tallRight = out.right && s.tall.right && !out.lowerRight
        if (tallLeft) out.left.height = h
        if (tallRight) out.right.height = h
        const from = p => p ? p.width + gap : 0
        out.picture = { x: from(out.left), y: 0, width: w - from(out.left) - from(out.right), height: top }
        const l = from(out.lowerLeft ?? (tallLeft ? out.left : null)), r = from(out.lowerRight ?? (tallRight ? out.right : null))
        out.timeline = { x: l, y: top + gap, width: w - l - r, height: high }
        return out
    }
    Item {
        id: body
        anchors.fill: parent
        z: 1

        // The places, with their tabs. The panels lie over them, below the tabs.
        Repeater {
            model: root.places
            Item {
                id: side
                    required property string modelData
                readonly property string place: modelData
                readonly property var box: root.boxes[place] ?? null
                readonly property var shown: box ? root.shownIn(place) : []
                readonly property string front: box ? root.frontOf(place) : ""
                readonly property bool folded: box?.folded ?? false
                readonly property bool open: box !== null && (!folded || root.over === place)
                readonly property bool atLeft: place === "left" || place === "lowerLeft"
                readonly property real wide: open && folded ? box.opened : box?.width ?? 0
                visible: box !== null
                x: box ? (atLeft ? box.x : box.x + box.width - wide) : 0
                y: box?.y ?? 0
                z: folded && open ? 3 : 1
                width: wide; height: box?.height ?? 0

                Rectangle { anchors.fill: parent; color: Theme.panel }
                MouseArea { anchors.fill: parent }  // nothing underneath should feel a click

                // Folded: a button for every panel.
                Column {
                    visible: !side.open
                    x: 5; y: 5; spacing: 4
                    Repeater {
                        model: side.open ? [] : side.shown
                        IconButton {
                            required property string modelData
                            readonly property DockPanel panel: root.panel(modelData)
                            symbol: panel?.symbol ?? ""; tip: panel?.shows ?? ""
                            onClicked: root.show(modelData)
                        }
                    }
                }
                Item {
                    id: head
                    visible: side.open
                    width: parent.width; height: root.bar
                    readonly property real room: width - tools.width - 8
                    // Those behind lose their words when there is no room for all.
                    readonly property bool tight: words.width + side.shown.length * 15 > room
                    Row { id: words; visible: false; Repeater { model: side.shown; Label { required property string modelData; text: root.panel(modelData)?.title ?? ""; font.pixelSize: 13 } } }
                    Row {
                        id: tabs
                        x: 4; y: 2
                        spacing: 1
                        Repeater {
                            model: side.shown
                            AbstractButton {
                                id: tab
                                required property string modelData
                                readonly property DockPanel panel: root.panel(modelData)
                                readonly property bool front: side.front === modelData
                                readonly property bool wordless: head.tight && !front
                                text: wordless ? "" : panel?.title ?? ""
                                readonly property string tip: wordless ? panel?.title ?? "" : ""
                                height: 34; width: wordless ? 34 : Math.min(name.implicitWidth + 14, head.room - (side.shown.length - 1) * 35)
                                Accessible.role: Accessible.PageTab
                                Accessible.name: panel?.title ?? ""
                                ToolTip.text: tip || qsTr("Drag it to move this panel")
                                ToolTip.visible: hovered && !hold.moving
                                ToolTip.delay: 700
                                background: Rectangle {
                                    radius: 5; color: tab.hovered && !tab.front ? Theme.raised : "transparent"
                                    Rectangle { visible: tab.front && side.shown.length > 1; anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter } width: parent.width - 14; height: 2; radius: 1; color: Theme.accent }
                                }
                                contentItem: Item {
                                    Icon { visible: tab.wordless; anchors.centerIn: parent; name: tab.panel?.symbol ?? "clip"; color: Theme.quiet }
                                    Label { id: name; visible: !tab.wordless; anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width); elide: Text.ElideRight; text: tab.panel?.title ?? ""; color: tab.front ? Theme.text : Theme.quiet; font { pixelSize: 13; bold: tab.front } }
                                }
                                MouseArea {
                                    id: hold
                                    anchors.fill: parent
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    preventStealing: true
                                    property point from
                                    property bool moving: false
                                    cursorShape: moving ? Qt.ClosedHandCursor : Qt.ArrowCursor
                                    onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); moving = false }
                                    onPositionChanged: mouse => {
                                        if (!(mouse.buttons & Qt.LeftButton)) return
                                        if (Math.abs(mouse.x - from.x) + Math.abs(mouse.y - from.y) > 8) moving = true
                                        if (moving) carry.over(tab.modelData, mapToItem(root, mouse.x, mouse.y))
                                    }
                                    onReleased: mouse => {
                                        if (moving) carry.drop(mapToGlobal(mouse.x, mouse.y))
                                        else if (mouse.button === Qt.RightButton) options.show(tab.modelData, side)
                                        else if (!tab.front) root.change(s => { s.front[side.place] = tab.modelData })
                                        moving = false
                                    }
                                    onCanceled: { moving = false; carry.name = "" }
                                }
                            }
                        }
                    }
                    Row {
                        id: tools
                        anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter }
                        IconButton { visible: root.panel(side.front)?.helps ?? false; implicitWidth: 28; implicitHeight: 30; symbolSize: 18; symbol: "help"; tip: qsTr("Help with this"); onClicked: root.panel(side.front).helpWanted() }
                        IconButton { implicitWidth: 26; implicitHeight: 30; symbolSize: 18; symbol: "more"; tip: qsTr("Move or close this panel"); onClicked: options.show(side.front, side) }
                        IconButton {
                            implicitWidth: 28; implicitHeight: 30; symbolSize: 18
                            symbol: side.atLeft ? "previous" : "next"
                            tip: root.panel(side.front)?.hides ?? ""
                            onClicked: root.over === side.place ? root.over = "" : root.fold(side.place, true)
                        }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
                }
            }
        }

        // The edges.
        Edge {
            upright: false
            x: root.boxes.timeline.x; width: root.boxes.timeline.width
            y: root.boxes.timeline.y - root.gap; height: root.gap
            Accessible.name: qsTr("Drag to make the timeline higher or lower")
            readonly property string tip: Accessible.name
            onBegan: begin = root.boxes.timeline.height
            onMoved: by => root.change(s => { s.size.lower = Math.max(140, Math.min(root.height - 260 - root.gap, begin - by)) })
            onDoubleClicked: root.change(s => { s.size.lower = 0 })
        }
        Repeater {
            model: root.places
            Edge {
                    required property string modelData
                readonly property var box: root.boxes[modelData] ?? null
                readonly property bool atLeft: modelData === "left" || modelData === "lowerLeft"
                readonly property string tip: Accessible.name
                Accessible.name: atLeft ? qsTr("Drag to make the left side wider or narrower") : qsTr("Drag to make the right side wider or narrower")
                visible: box !== null
                enabled: box !== null && !box.folded
                x: box ? (atLeft ? box.x + box.width : box.x - root.gap) : 0
                y: box?.y ?? 0; width: root.gap; height: box?.height ?? 0
                onBegan: begin = box.width
                onMoved: by => root.change(s => { s.size[modelData] = Math.round(Math.max(Math.max(...root.shownIn(modelData).map(n => root.panel(n).least)), Math.min(root.width * 0.6, begin + (atLeft ? by : -by)))) })
                onDoubleClicked: root.change(s => { s.size[modelData] = root.usual.size[modelData] })
            }
        }

        // While a tab is dragged: where it can go.
        Item {
            z: 10
            anchors.fill: parent
            visible: carry.name !== ""
            Repeater {
                model: carry.name !== "" ? carry.spots() : []
                Rectangle {
                    required property var modelData
                    readonly property bool on: carry.spot?.place === modelData.place
                    x: modelData.x + 3; y: modelData.y + 3; width: modelData.width - 6; height: modelData.height - 6
                    radius: 6; color: on ? "#504c9ffe" : "#204c9ffe"
                    border { width: on ? 2 : 1; color: Theme.accent }
                }
            }
            Rectangle {
                readonly property var box: root.boxes.picture
                readonly property bool on: carry.spot?.place === ""
                x: box.x + box.width / 2 - 130; y: box.height / 2 - 50; width: 260; height: 100
                radius: 6; color: on ? "#a04c9ffe" : "#c01c1f24"
                border { width: on ? 2 : 1; color: Theme.accent }
                Label { anchors.centerIn: parent; text: qsTr("In a window of its own"); color: Theme.text; font.pixelSize: 13 }
            }
            Rectangle {
                x: carry.at.x + 10; y: carry.at.y + 8
                width: ghost.implicitWidth + 24; height: 32; radius: 5
                color: Theme.clip; border { width: 1; color: Theme.accent }
                Label { id: ghost; anchors.centerIn: parent; text: root.panel(carry.name)?.title ?? ""; color: Theme.text; font.pixelSize: 13 }
            }
        }
    }

    Item { id: middle; anchors.fill: parent }  // after the panels, for whoever goes from one thing to the next with the keyboard
    Repeater {
        model: ["picture", "timeline"]
        Item {
            id: part
            required property string modelData
            readonly property Item what: root[modelData]
            readonly property var box: root.boxes[modelData]
            Component.onCompleted: { what.parent = middle; what.x = Qt.binding(() => part.box.x); what.y = Qt.binding(() => part.box.y); what.width = Qt.binding(() => part.box.width); what.height = Qt.binding(() => part.box.height) }
        }
    }
    Instantiator {
        model: root.begun ? root.panels.length : 0
        delegate: QtObject {
            id: seat
            required property int index
            readonly property DockPanel panel: root.panels[index]
            readonly property string place: root.placeOf(panel.name)
            readonly property var box: root.boxes[place] ?? null
            readonly property bool apart: root.floats(panel)
            readonly property bool opened: root.over === place
            readonly property real wide: box?.folded ? box.opened : box?.width ?? 0
            Component.onCompleted: {
                const p = panel
                p.visible = Qt.binding(() => p.available && (seat.apart || (seat.box !== null && (!seat.box.folded || seat.opened) && root.frontOf(seat.place) === p.name)))
                p.x = Qt.binding(() => seat.apart || !seat.box ? 0 : seat.place === "left" || seat.place === "lowerLeft" ? seat.box.x : seat.box.x + seat.box.width - seat.wide)
                p.y = Qt.binding(() => seat.apart || !seat.box ? 0 : seat.box.y + root.bar)
                p.z = Qt.binding(() => seat.box?.folded ? 4 : 2)
                p.width = Qt.binding(() => seat.apart ? p.parent?.width ?? 0 : seat.wide)
                p.height = Qt.binding(() => seat.apart ? p.parent?.height ?? 0 : Math.max(0, (seat.box?.height ?? 0) - root.bar))
            }
        }
    }
    Instantiator {
        id: windows
        model: root.begun ? root.panels.length : 0
        delegate: FloatingPanel {
            required property int index
            panel: root.panels[index]
            transientParent: root.Window.window
            palette: root.Window.window?.palette
            visible: root.floats(panel) && panel.available
            place: root.layout.floating[panel.name] ?? null
            onBackWanted: root.putBack(panel.name)
            onPlaced: where => { if (root.floats(panel)) root.change(s => { s.floating[panel.name] = where }) }
        }
    }

    // ---- Dragging the edges

    component Edge: MouseArea {
        id: edge
        property bool upright: true
        property real begin
        property point from
        signal began()
        signal moved(real by)
        z: 2
        hoverEnabled: true
        preventStealing: true
        cursorShape: upright ? Qt.SplitHCursor : Qt.SplitVCursor
        onPressed: mouse => { from = mapToItem(root, mouse.x, mouse.y); began() }
        onPositionChanged: mouse => { if (!pressed) return; const p = mapToItem(root, mouse.x, mouse.y); moved(upright ? p.x - from.x : p.y - from.y) }
        Rectangle {
            anchors.centerIn: parent
            width: edge.upright ? 2 : 40; height: edge.upright ? 40 : 2; radius: 1
            color: edge.containsMouse || edge.pressed ? Theme.accent : Theme.line
        }
    }

    // ---- Dragging a tab

    QtObject {
        id: carry
        property string name: ""
        property point at
        property var spot: null  // { place, at, x, y, width, height, words }; place is empty for a window of its own
        // Where a panel would go: the place that is there, or the edge where it would come.
        function spots() {
            const b = root.boxes, out = [], w = root.width, h = root.height
            const edge = Math.min(240, w * 0.2)
            for (const p of root.places) {
                const lower = p.startsWith("lower"), left = p === "left" || p === "lowerLeft", middle = lower ? b.timeline : b.picture
                out.push(b[p] ? Object.assign({ place: p }, b[p]) : { place: p, x: left ? middle.x : middle.x + middle.width - edge, y: middle.y, width: edge, height: middle.height })
            }
            return out
        }
        function over(what, p) {
            name = what
            at = p
            if (p.x < 0 || p.y < 0 || p.x > root.width || p.y > root.height) { spot = { place: "" }; return }
            const hit = spots().find(s => p.x >= s.x && p.x <= s.x + s.width && p.y >= s.y && p.y <= s.y + s.height)
            const b = root.boxes.picture
            if (!hit) { spot = p.y < b.height ? { place: "", x: b.x + b.width / 2 - 130, y: b.height / 2 - 50, width: 260, height: 100 } : null; return }
            // Among the tabs that are there it takes the place under the mouse.
            const others = root.shownIn(hit.place).filter(n => n !== what)
            spot = Object.assign({ at: p.y < hit.y + root.bar ? Math.min(others.length, Math.max(0, Math.round((p.x - hit.x) / hit.width * others.length))) : others.length }, hit)
        }
        function drop(where) {
            const what = name, to = spot
            name = ""
            spot = null
            if (!to) return
            if (to.place) root.move(what, to.place, to.at)
            else root.undock(what, Math.round(where.x) - 60, Math.round(where.y) - 12)
        }
    }

    // ---- The same by clicking

    Menu {
        id: options
        property string name: ""
        property string at: ""
        function show(what, side) { name = what; at = side.place; popup(side, side.atLeft ? Math.max(0, side.width - 240) : 0, root.bar) }
        implicitWidth: 240
        padding: 4
        background: Rectangle { color: Theme.raised; border.color: Theme.line; radius: 6 }
        delegate: MenuItem {
            id: entry
            implicitHeight: 32
            opacity: enabled ? 1 : 0.4
            contentItem: Text { text: entry.text; color: Theme.text; font.pixelSize: 13; verticalAlignment: Text.AlignVCenter }
            background: Rectangle { color: entry.highlighted ? Theme.line : "transparent"; radius: 4 }
        }
        Action { text: qsTr("Move to the left"); enabled: options.at !== "left"; onTriggered: root.move(options.name, "left") }
        Action { text: qsTr("Move to the right"); enabled: options.at !== "right"; onTriggered: root.move(options.name, "right") }
        Action { text: qsTr("Move to the left of the timeline"); enabled: options.at !== "lowerLeft"; onTriggered: root.move(options.name, "lowerLeft") }
        Action { text: qsTr("Move to the right of the timeline"); enabled: options.at !== "lowerRight"; onTriggered: root.move(options.name, "lowerRight") }
        Action { text: qsTr("Open in a window of its own"); onTriggered: { const p = root.mapToGlobal(root.width / 2 - 170, 80); root.undock(options.name, Math.round(p.x), Math.round(p.y)) } }
        Action { text: qsTr("Close this panel"); onTriggered: root.hide(options.name) }
    }
}
