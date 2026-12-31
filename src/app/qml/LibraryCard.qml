import QtQuick
import QtQuick.Controls
import "."

// One thing in a library: a picture with its name. Click it to use it, or drag it onto the timeline.
Item {
    id: root
    property string text
    property string about
    property bool on: false      // in use where the playhead is
    property var thing: null     // see Timeline.carryOver
    readonly property bool hovered: hover.hovered
    default property alias picture: frame.data
    signal chosen()
    signal carried(var thing, real x, real y)
    signal dropped(bool put)
    implicitHeight: frame.height + 24
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.checked: on
    Accessible.description: about
    Accessible.onPressAction: chosen()
    activeFocusOnTab: true
    Keys.onReturnPressed: chosen()
    HoverHandler { id: hover }
    ToolTip.text: about
    ToolTip.visible: hover.hovered && !hold.carrying
    ToolTip.delay: 700
    Item {
        id: frame
        width: parent.width; height: Math.round(width * 9 / 16)
        clip: true
    }
    Rectangle {
        anchors.fill: frame
        color: "transparent"; radius: 3
        border { width: root.on ? 2 : 1; color: root.on || root.activeFocus ? Theme.accent : root.hovered ? Theme.quiet : Theme.line }
    }
    Rectangle {
        visible: root.on
        anchors { right: frame.right; top: frame.top; margins: 4 }
        width: 18; height: 18; radius: 9; color: Theme.accent
        Icon { anchors.centerIn: parent; name: "tick"; color: "#0b1a2b"; width: 16; height: 16 }
    }
    Label { anchors { top: frame.bottom; topMargin: 3 } width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: root.text; color: root.on || root.hovered ? Theme.text : Theme.quiet; font.pixelSize: 12 }
    CarryArea {
        id: hold
        anchors.fill: parent
        thing: root.thing
        words: root.text
        onChosen: root.chosen()
        onCarried: (thing, x, y) => root.carried(thing, x, y)
        onDropped: put => root.dropped(put)
    }
}
