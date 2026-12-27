import QtQuick
import QtQuick.Controls
import "."

// The curve of one move, with two handles to pull it into shape.
Rectangle {
    id: root
    property var way: null
    property real now: -1  // how far the playhead is through the move, 0 to 1
    signal shaped(var curve)
    readonly property var c: way?.curve ?? [1 / 3, 0, 2 / 3, 1]
    readonly property bool jumps: way?.ease === 4
    color: Theme.window
    radius: 6
    clip: true

    // Room above and below for curves that go past a keyframe: progress runs from -0.5 to 1.5.
    Item {
        id: plot
        x: 16; width: parent.width - 32
        height: (parent.height - 20) / 2; y: 10 + height / 2
        Repeater {
            model: 2
            Rectangle { required property int index; x: -8; width: plot.width + 16; y: index * plot.height; height: 1; color: Theme.line }
        }
        Rectangle { visible: root.now >= 0 && root.now <= 1; x: root.now * plot.width; y: -plot.height; width: 1; height: 3 * plot.height; color: Theme.playhead; opacity: 0.8 }
        CurveShape { anchors.fill: parent; way: root.way; color: Theme.accent; thickness: 2.5 }
        Repeater {
            model: root.jumps ? 0 : 2
            Item {
                id: end
                required property int index
                property string label: index === 0 ? qsTr("Drag to change how the move starts") : qsTr("Drag to change how the move ends")
                readonly property real baseX: index * plot.width
                readonly property real baseY: (1 - index) * plot.height
                readonly property real dx: x + width / 2 - baseX
                readonly property real dy: y + height / 2 - baseY
                x: root.c[index * 2] * plot.width - width / 2; y: (1 - root.c[index * 2 + 1]) * plot.height - height / 2
                width: 24; height: 24
                Accessible.name: label
                Rectangle {
                    x: end.baseX - end.x; y: end.baseY - end.y - height / 2
                    width: Math.hypot(end.dx, end.dy); height: 1.5
                    transformOrigin: Item.Left
                    rotation: Math.atan2(end.dy, end.dx) * 180 / Math.PI
                    color: Theme.quiet
                }
                Rectangle { anchors.centerIn: parent; width: 13; height: 13; radius: 7; color: grab.pressed || grab.containsMouse ? "white" : Theme.text; border { width: 2; color: Theme.accent } }
                MouseArea {
                    id: grab
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    onPositionChanged: mouse => {
                        if (!pressed) return
                        const p = mapToItem(plot, mouse.x, mouse.y), next = Array.from(root.c)
                        const y = 1 - p.y / plot.height
                        next[end.index * 2] = Math.max(0, Math.min(1, p.x / plot.width))
                        // Level with a keyframe is what people want most, so it holds on there.
                        next[end.index * 2 + 1] = Math.abs(y - end.index) < 0.05 ? end.index : Math.max(-0.5, Math.min(1.5, y))
                        root.shaped(next)
                    }
                    ToolTip.text: end.label
                    ToolTip.visible: containsMouse && !pressed
                    ToolTip.delay: 500
                }
            }
        }
    }
    Label { x: 8; y: 6; text: qsTr("How far"); color: Theme.quiet; font.pixelSize: 11 }
    Label { anchors { right: parent.right; bottom: parent.bottom; margins: 6 } text: qsTr("Time"); color: Theme.quiet; font.pixelSize: 11 }
}
