import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The editing tools, and below them the ruler and one row for each part of the edit.
// Everything on the rows is placed with xOf(seconds), so further rows and clips can join them.
Rectangle {
    id: root
    color: Theme.panel
    readonly property real frameTime: player.fps > 0 ? 1 / player.fps : 1 / 30
    readonly property int headings: 104
    readonly property int inset: 14  // room for the handles at both ends
    property real zoom: 1
    readonly property real maxZoom: Math.max(1, Math.min(60, player.duration / 2))
    readonly property real scaleX: Math.max(1, view.width - 2 * inset) * zoom / Math.max(0.01, player.duration)
    function xOf(t) { return inset + t * scaleX }
    function timeAt(x) { return Math.max(0, Math.min(player.duration, (x - inset) / scaleX)) }
    // Zooms about the playhead when it is in sight, otherwise about the middle.
    function zoomTo(z) {
        const seen = xOf(player.position) - view.contentX
        const x = seen >= 0 && seen <= view.width ? seen : view.width / 2
        const t = timeAt(view.contentX + x)
        zoom = Math.max(1, Math.min(maxZoom, z))
        view.contentX = Math.max(0, Math.min(view.contentWidth - view.width, xOf(t) - x))
    }
    function follow() {
        const x = xOf(player.position) - view.contentX
        if (zoom > 1 && !scrub.pressed && (x < 0 || x > view.width - inset))
            view.contentX = Math.max(0, Math.min(view.contentWidth - view.width, xOf(player.position) - (player.playing ? inset : view.width / 2)))
    }
    Connections {
        target: player
        function onPositionChanged() { root.follow() }
        function onClipChanged() { root.zoom = Math.min(root.zoom, root.maxZoom); if (root.zoom === 1) view.contentX = 0 }
    }

    component Divider: Rectangle { implicitWidth: 1; implicitHeight: 20; color: Theme.line; Layout.leftMargin: 6; Layout.rightMargin: 6 }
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
    component TrimHandle: Rectangle {
        id: handle
        property bool atEnd
        property string label
        signal dragged(real seconds)
        x: root.xOf(atEnd ? project.trimEnd : project.trimStart) - (atEnd ? width : 0)
        width: 10; height: parent.height; radius: 3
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
            property real offset
            onPressed: mouse => { player.pause(); offset = mapToItem(sheet, mouse.x, 0).x - root.xOf(handle.atEnd ? project.trimEnd : project.trimStart) }
            onPositionChanged: mouse => { if (pressed) { handle.dragged(root.timeAt(mapToItem(sheet, mouse.x, 0).x - offset)); handle.show(true) } }
            onReleased: handle.show(false)
            ToolTip.text: handle.label
            ToolTip.visible: containsMouse && !pressed
            ToolTip.delay: 500
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.rightMargin: 12
            Layout.preferredHeight: 44
            enabled: player.loaded
            spacing: 2
            IconButton { symbol: "undo"; tip: qsTr("Undo"); enabled: project.canUndo; onClicked: project.undo() }
            IconButton { symbol: "redo"; tip: qsTr("Redo"); enabled: project.canRedo; onClicked: project.redo() }
            Divider {}
            IconButton { symbol: "trimStart"; text: qsTr("Start here"); tip: qsTr("Cut everything before the playhead"); onClicked: project.trimStartHere() }
            IconButton { symbol: "trimEnd"; text: qsTr("End here"); tip: qsTr("Cut everything after the playhead"); onClicked: project.trimEndHere() }
            IconButton { visible: project.trimmed; symbol: "clear"; text: qsTr("Clear trim"); tip: qsTr("Use the whole clip again"); onClicked: project.clearTrim() }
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
            Label { visible: ease.visible; text: qsTr("Move to next"); color: Theme.quiet; font.pixelSize: 13; Layout.leftMargin: 8; Layout.rightMargin: 4 }
            ComboBox {
                id: ease
                visible: player.is360 && project.moveKey >= 0
                Accessible.name: qsTr("How the view moves to the next keyframe")
                model: [qsTr("Smooth"), qsTr("Constant speed"), qsTr("Gentle start"), qsTr("Gentle stop"), qsTr("Jump")]
                currentIndex: project.ease
                onActivated: index => { project.ease = index; currentIndex = Qt.binding(() => project.ease) }
                Layout.preferredWidth: 150; Layout.preferredHeight: 32
            }
            Item { Layout.fillWidth: true }
            IconButton { symbol: "zoomOut"; tip: qsTr("Show more of the timeline"); enabled: root.zoom > 1; onClicked: root.zoomTo(root.zoom / 1.5) }
            SlimSlider {
                Accessible.name: qsTr("Timeline zoom")
                visible: root.width >= 1080  // the buttons beside it do the same
                enabled: root.maxZoom > 1
                value: root.maxZoom > 1 ? Math.log(root.zoom) / Math.log(root.maxZoom) : 0
                onMoved: { root.zoomTo(Math.pow(root.maxZoom, value)); value = Qt.binding(() => root.maxZoom > 1 ? Math.log(root.zoom) / Math.log(root.maxZoom) : 0) }
                Layout.preferredWidth: 100
            }
            IconButton { symbol: "zoomIn"; tip: qsTr("Show the timeline in more detail"); enabled: root.zoom < root.maxZoom; onClicked: root.zoomTo(root.zoom * 1.5) }
            IconButton { symbol: "fit"; tip: qsTr("Fit the whole clip"); enabled: root.zoom > 1; onClicked: root.zoomTo(1) }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        Item {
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
                Row { heading: qsTr("Video"); symbol: "clip"; height: 56 }
                Row { heading: qsTr("Camera"); symbol: "view"; height: 30; visible: player.is360 || !player.loaded }
                Row { heading: qsTr("Tracking"); symbol: "track"; height: 22; visible: player.is360 && project.following }
            }
            Label { visible: !player.loaded; x: root.headings + 16; y: ruler.height; height: 56; verticalAlignment: Text.AlignVCenter; text: qsTr("Your clip appears here when you open it"); color: Theme.quiet }

            Flickable {
                id: view
                x: root.headings
                width: parent.width - x; height: parent.height
                visible: player.loaded
                clip: true
                interactive: false
                contentWidth: width * root.zoom + 2 * root.inset * (1 - root.zoom)
                contentHeight: height
                ScrollBar.horizontal: ScrollBar { policy: root.zoom > 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                WheelHandler {
                    acceptedModifiers: Qt.ControlModifier
                    onWheel: event => root.zoomTo(root.zoom * Math.pow(1.002, event.angleDelta.y))
                }
                WheelHandler {
                    acceptedModifiers: Qt.NoModifier
                    onWheel: event => view.contentX = Math.max(0, Math.min(view.contentWidth - view.width, view.contentX - event.angleDelta.y - event.angleDelta.x))
                }
                Item {
                    id: sheet
                    width: view.contentWidth; height: view.height

                    // The ruler. Its marks are only made for the part in sight.
                    Item {
                        id: ruler
                        width: parent.width; height: 28
                        readonly property real step: [0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800].find(s => s * root.scaleX >= 80) ?? 3600
                        readonly property int first: Math.floor(root.timeAt(view.contentX) / step)
                        function name(t) {
                            const m = Math.floor(t / 60 + 1e-6), s = t - m * 60
                            return m + ":" + (ruler.step < 1 ? s.toFixed(1).padStart(4, "0") : String(Math.round(s)).padStart(2, "0"))
                        }
                        Repeater {
                            model: Math.max(0, Math.ceil(view.width / (ruler.step * root.scaleX)) + 2)
                            Item {
                                required property int index
                                readonly property real time: (ruler.first + index) * ruler.step
                                visible: time <= player.duration
                                x: root.xOf(time); height: ruler.height
                                Rectangle { y: 16; width: 1; height: 8; color: Theme.quiet }
                                Label { x: 5; y: 5; visible: parent.x + 5 + width <= sheet.width; text: ruler.name(time); color: Theme.quiet; font { pixelSize: 11; features: { "tnum": 1 } } }
                                Repeater {
                                    model: 4
                                    Rectangle { required property int index; x: (index + 1) * ruler.step * root.scaleX / 5; y: 20; width: 1; height: 4; color: Theme.line }
                                }
                            }
                        }
                    }
                    // Pressing or dragging anywhere but on a handle or a keyframe moves the playhead.
                    MouseArea {
                        id: scrub
                        anchors.fill: parent
                        property bool wasPlaying
                        onPressed: mouse => { wasPlaying = player.playing; player.pause(); player.seek(root.timeAt(mouse.x), true) }
                        onPositionChanged: mouse => player.seek(root.timeAt(mouse.x), true)
                        onReleased: mouse => { player.seek(root.timeAt(mouse.x)); if (wasPlaying) player.play() }
                    }

                    Item {
                        id: video
                        y: rows.y; width: parent.width; height: 56
                        Rectangle { x: root.xOf(0); width: root.xOf(player.duration) - x; height: parent.height; radius: 4; color: Theme.raised; opacity: 0.6 }
                        Rectangle {
                            id: kept
                            x: root.xOf(project.trimStart); width: Math.max(2, root.xOf(project.trimEnd) - x); height: parent.height
                            radius: 4; color: Theme.clip; clip: true
                            Label {
                                x: Math.max(18, view.contentX - kept.x + 8); y: 8
                                width: Math.max(0, kept.width - x - 14)
                                text: player.title; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle
                            }
                        }
                        TrimHandle { label: qsTr("Drag to trim the start"); onDragged: s => project.trimStart = s }
                        TrimHandle { atEnd: true; label: qsTr("Drag to trim the end"); onDragged: s => project.trimEnd = s }
                    }

                    Item {
                        id: camera
                        visible: player.is360
                        y: video.y + video.height + 4; width: parent.width; height: 30
                        Label {
                            visible: project.keyCount === 0
                            x: view.contentX + 24; height: parent.height
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("Add a keyframe to start moving the camera"); color: Theme.quiet; font.pixelSize: 12
                        }
                        Rectangle {
                            visible: project.keyCount > 1
                            x: root.xOf(project.keyTimes[0] ?? 0); width: root.xOf(project.keyTimes[project.keyCount - 1] ?? 0) - x
                            y: (parent.height - height) / 2; height: 2; color: Theme.quiet
                        }
                        Repeater {
                            model: player.is360 ? project.keyCount : 0
                            Item {
                                id: key
                                required property int index
                                readonly property real time: project.keyTimes[index] ?? 0
                                readonly property bool current: project.currentKey === index
                                x: root.xOf(time) - width / 2
                                width: 22; height: camera.height
                                z: current ? 1 : 0
                                Accessible.name: qsTr("Keyframe %1").arg(index + 1)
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
                                        player.seek(key.time)
                                    }
                                    onPositionChanged: mouse => {
                                        if (!pressed) return
                                        const x = mapToItem(sheet, mouse.x, 0).x
                                        if (Math.abs(x - from) > 3) moving = true
                                        if (moving) project.moveKeyframe(key.index, root.timeAt(x))
                                    }
                                    onReleased: if (moving) player.seek(key.time)
                                    ToolTip.text: qsTr("Click to go here, drag to move it in time")
                                    ToolTip.visible: containsMouse && !pressed
                                    ToolTip.delay: 700
                                }
                            }
                        }
                    }

                    Rectangle {
                        visible: project.following && player.is360
                        x: root.xOf(project.followStart); width: Math.max(4, root.xOf(project.followEnd) - x)
                        y: camera.y + camera.height + 4; height: 22; radius: 4
                        color: Theme.follow
                        clip: true
                        Accessible.name: qsTr("The view follows the subject here")
                        Label { x: 10; height: parent.height; verticalAlignment: Text.AlignVCenter; text: qsTr("Follows the subject"); color: "white"; font.pixelSize: 11 }
                    }

                    Item {
                        id: playhead
                        x: root.xOf(player.position); height: parent.height
                        z: 2
                        Rectangle { x: -1; y: 8; width: 2; height: parent.height; color: Theme.playhead }
                        Rectangle { x: -6; y: 2; width: 12; height: 12; radius: 3; color: Theme.playhead }
                        Rectangle { x: -4; y: 9; width: 8; height: 8; rotation: 45; color: Theme.playhead }
                    }
                }
            }
        }
    }
}
