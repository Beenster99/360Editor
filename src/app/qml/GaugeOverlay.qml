import QtQuick
import "."

// Lets the GPS gauges in the picture be clicked and dragged. The gauges themselves are part of the picture.
Item {
    id: root
    visible: !project.previewing && !player.playing && !tracker.picking && !tracker.running && gps.files.length > 0
    readonly property var names: [qsTr("Speed in the picture"), qsTr("Route in the picture"), qsTr("Elevation in the picture")]
    Repeater {
        model: root.visible ? 3 : 0
        Rectangle {
            id: frame
            required property int index
            readonly property var gauge: gps.gauges[index]
            property string label: root.names[index]
            visible: gauge.on && gauge.there
            x: gauge.box.x * root.width; y: gauge.box.y * root.height
            width: gauge.box.width * root.width; height: gauge.box.height * root.height
            color: "transparent"; radius: 3
            border { width: area.containsMouse || area.pressed ? 1 : 0; color: area.pressed ? Theme.accent : "white" }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.SizeAllCursor
                property point from
                property point was
                property bool moved: false
                onPressed: mouse => {
                    gps.open = true
                    moved = false
                    from = mapToItem(root, mouse.x, mouse.y)
                    was = Qt.point(frame.gauge.box.x + frame.gauge.box.width / 2, frame.gauge.box.y + frame.gauge.box.height / 2)
                }
                onPositionChanged: mouse => {
                    if (!pressed) return
                    const at = mapToItem(root, mouse.x, mouse.y)
                    if (!moved && Math.hypot(at.x - from.x, at.y - from.y) < 3) return
                    moved = true
                    gps.setGauge(frame.index, { x: was.x + (at.x - from.x) / root.width, y: was.y + (at.y - from.y) / root.height })
                }
            }
        }
    }
}
