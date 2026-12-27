import QtQuick
import "."

// Lets the titles in the picture be clicked and dragged. The words themselves are part of the picture.
Item {
    id: root
    visible: !project.previewing && !player.playing && !tracker.picking && !tracker.running && !shadow.picking
    readonly property var titles: project.titles  // asked for once for each change, not by every title
    // Where a dragged title is held, in the middle of the picture.
    property bool middleX: false
    property bool middleY: false
    Rectangle { visible: root.middleX; anchors.horizontalCenter: parent.horizontalCenter; width: 1; height: parent.height; color: Theme.accent }
    Rectangle { visible: root.middleY; anchors.verticalCenter: parent.verticalCenter; height: 1; width: parent.width; color: Theme.accent }
    Repeater {
        model: root.visible ? root.titles.length : 0
        Rectangle {
            id: frame
            required property int index
            readonly property var title: root.titles[index] ?? ({ start: 0, end: 0, box: Qt.rect(0, 0, 0, 0), x: 0, y: 0 })
            readonly property bool chosen: project.title === index
            property string label: qsTr("Title %1 in the picture").arg(index + 1)
            visible: project.now >= title.start - 0.001 && project.now < title.end
            x: title.box.x * root.width; y: title.box.y * root.height
            width: title.box.width * root.width; height: title.box.height * root.height
            color: "transparent"; radius: 3
            border { width: chosen ? 2 : area.containsMouse ? 1 : 0; color: chosen ? Theme.accent : "white" }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.SizeAllCursor
                property point from
                property point was
                property point middle
                onPressed: mouse => {
                    project.title = frame.index
                    from = mapToItem(root, mouse.x, mouse.y)
                    was = Qt.point(frame.title.x, frame.title.y)
                    middle = Qt.point(frame.title.box.x + frame.title.box.width / 2, frame.title.box.y + frame.title.box.height / 2)
                }
                onPositionChanged: mouse => {
                    if (!pressed) return
                    const at = mapToItem(root, mouse.x, mouse.y)
                    if (Math.hypot(at.x - from.x, at.y - from.y) < 3 && was.x === frame.title.x && was.y === frame.title.y) return
                    let dx = (at.x - from.x) / root.width, dy = (at.y - from.y) / root.height
                    root.middleX = Math.abs(middle.x + dx - 0.5) * root.width < 8
                    root.middleY = Math.abs(middle.y + dy - 0.5) * root.height < 8
                    if (root.middleX) dx = 0.5 - middle.x
                    if (root.middleY) dy = 0.5 - middle.y
                    project.setTitle(frame.index, { x: was.x + dx, y: was.y + dy })
                }
                onReleased: root.middleX = root.middleY = false
                onCanceled: root.middleX = root.middleY = false
            }
        }
    }
}
