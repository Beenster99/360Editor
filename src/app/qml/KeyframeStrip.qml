import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Trim handles and keyframes, lined up with the timeline slider below.
Rectangle {
    id: root
    color: Theme.panel
    implicitHeight: column.implicitHeight + Theme.gap
    // The slider's handle stops this far from its ends.
    readonly property real inset: 20
    readonly property real span: Math.max(1, strip.width - 2 * inset)
    readonly property real frameTime: player.fps > 0 ? 1 / player.fps : 1 / 30
    function xOf(t) { return inset + (player.duration > 0 ? t / player.duration : 0) * span }
    function timeAt(x) { return Math.max(0, Math.min(1, (x - inset) / span)) * player.duration }

    component Tool: Button {
        property string tip
        opacity: enabled ? 1 : 0.4
        ToolTip.text: tip
        ToolTip.visible: hovered && tip
        ToolTip.delay: 500
        Accessible.description: tip
    }

    component TrimHandle: Rectangle {
        id: handle
        property bool atEnd
        property string label
        signal dragged(real seconds)
        x: root.xOf(atEnd ? project.trimEnd : project.trimStart) - (atEnd ? 0 : width)
        width: 8; height: strip.height; radius: 2
        color: grab.pressed || grab.containsMouse ? "white" : Theme.warning
        Accessible.name: label
        function show(scrubbing) { player.seek(atEnd ? project.trimEnd - root.frameTime : project.trimStart, scrubbing) }
        MouseArea {
            id: grab
            anchors { fill: parent; leftMargin: handle.atEnd ? -2 : -6; rightMargin: handle.atEnd ? -6 : -2 }
            hoverEnabled: true
            cursorShape: Qt.SizeHorCursor
            onPressed: player.pause()
            onPositionChanged: mouse => { if (pressed) { handle.dragged(root.timeAt(mapToItem(strip, mouse.x, 0).x)); handle.show(true) } }
            onReleased: handle.show(false)
            ToolTip.text: handle.label
            ToolTip.visible: containsMouse && !pressed
            ToolTip.delay: 500
        }
    }

    ColumnLayout {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.gap; bottomMargin: 0 }
        spacing: 8
        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            Tool {
                visible: player.is360
                text: project.currentKey < 0 ? qsTr("Add keyframe") : qsTr("Remove keyframe")
                tip: project.currentKey < 0 ? qsTr("Remember this view at this moment (K)") : qsTr("Delete")
                onClicked: project.currentKey < 0 ? project.addKeyframe() : project.removeKeyframe(project.currentKey)
                Layout.preferredWidth: 140
            }
            Tool { visible: player.is360; enabled: project.keyCount > 0; text: "◀"; Accessible.name: tip; tip: qsTr("Previous keyframe (comma)"); onClicked: project.goToKeyframe(-1); Layout.preferredWidth: 36 }
            Tool { visible: player.is360; enabled: project.keyCount > 0; text: "▶"; Accessible.name: tip; tip: qsTr("Next keyframe (full stop)"); onClicked: project.goToKeyframe(1); Layout.preferredWidth: 36 }
            Label { visible: ease.visible; text: qsTr("Move to next"); color: Theme.quiet }
            ComboBox {
                id: ease
                visible: player.is360 && project.moveKey >= 0
                Accessible.name: qsTr("How the view moves to the next keyframe")
                model: [qsTr("Smooth"), qsTr("Constant speed"), qsTr("Gentle start"), qsTr("Gentle stop"), qsTr("Jump")]
                currentIndex: project.ease
                onActivated: index => { project.ease = index; currentIndex = Qt.binding(() => project.ease) }
                Layout.preferredWidth: 150
            }
            Item { Layout.fillWidth: true }
            Tool { text: qsTr("Start here"); tip: qsTr("Cut everything before this frame (I)"); onClicked: project.trimStartHere() }
            Tool { text: qsTr("End here"); tip: qsTr("Cut everything after this frame (O)"); onClicked: project.trimEndHere() }
            Tool { visible: project.trimmed; text: qsTr("Clear trim"); tip: qsTr("Use the whole clip again"); onClicked: project.clearTrim() }
        }
        Item {
            id: strip
            Layout.fillWidth: true
            implicitHeight: 26
            Rectangle {
                x: root.inset; width: root.span; height: parent.height
                color: Theme.window; radius: 3
            }
            Rectangle {
                x: root.xOf(project.trimStart); width: root.xOf(project.trimEnd) - x; height: parent.height
                color: Theme.raised
            }
            Rectangle {
                visible: project.following && player.is360
                x: root.xOf(project.followStart); width: Math.max(3, root.xOf(project.followEnd) - x)
                y: parent.height - height; height: 5; radius: 2
                color: Theme.accent
                Accessible.name: qsTr("The view follows the subject here")
            }
            Rectangle { x: root.xOf(player.position) - 1; width: 2; height: parent.height; color: Theme.quiet }
            MouseArea {
                anchors.fill: parent
                onPressed: mouse => { player.pause(); player.seek(root.timeAt(mouse.x)) }
            }
            TrimHandle { label: qsTr("Drag to trim the start"); onDragged: s => project.trimStart = s }
            TrimHandle { atEnd: true; label: qsTr("Drag to trim the end"); onDragged: s => project.trimEnd = s }
            Repeater {
                model: player.is360 ? project.keyCount : 0
                Item {
                    id: key
                    required property int index
                    readonly property real time: project.keyTimes[index] ?? 0
                    readonly property bool current: project.currentKey === index
                    x: root.xOf(time) - width / 2
                    width: 20; height: strip.height
                    z: current ? 1 : 0
                    Accessible.name: qsTr("Keyframe %1").arg(index + 1)
                    Rectangle {
                        anchors.centerIn: parent
                        width: 12; height: 12; rotation: 45
                        color: key.current ? Theme.accent : keyGrab.containsMouse ? "white" : Theme.text
                        border { width: 2; color: Theme.panel }
                    }
                    MouseArea {
                        id: keyGrab
                        anchors.fill: parent
                        hoverEnabled: true
                        property real from: 0
                        property bool moving: false
                        onPressed: mouse => {
                            from = mapToItem(strip, mouse.x, 0).x
                            moving = false
                            player.pause()
                            player.seek(key.time)
                        }
                        onPositionChanged: mouse => {
                            if (!pressed) return
                            const x = mapToItem(strip, mouse.x, 0).x
                            if (Math.abs(x - from) > 3) moving = true
                            if (moving) project.moveKeyframe(key.index, root.timeAt(x))
                        }
                        onReleased: if (moving) player.seek(key.time)
                    }
                }
            }
        }
    }
}
