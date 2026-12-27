import QtQuick
import QtQuick.Shapes
import "."

// Draws how a move goes: time to the right, how far along it is upwards. The curve runs from corner to corner.
Item {
    id: root
    property var way: null  // one of project.moves, or anything with its `ease` and `curve`
    property color color: Theme.text
    property real thickness: 1.8
    readonly property bool jumps: way?.ease === 4
    readonly property var c: way?.curve ?? [1 / 3, 0, 2 / 3, 1]
    Shape {
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: root.color
            strokeWidth: root.thickness
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            startX: 0; startY: root.height
            PathCubic {
                control1X: (root.jumps ? 1 : root.c[0]) * root.width; control1Y: (root.jumps ? 1 : 1 - root.c[1]) * root.height
                control2X: (root.jumps ? 1 : root.c[2]) * root.width; control2Y: (root.jumps ? 1 : 1 - root.c[3]) * root.height
                x: root.width; y: root.jumps ? root.height : 0
            }
            PathLine { x: root.width; y: 0 }
        }
    }
}
