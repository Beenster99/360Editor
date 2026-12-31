import QtQuick
import QtQuick.Controls
import "."

// The mouse on something in the list of clips: a click, or a drag to the timeline with a small picture of it under the mouse.
MouseArea {
    id: root
    property var thing: null  // what is dragged, see Timeline.carryOver. Null when it can't be
    property string words
    property string picture
    property bool carrying: false
    signal carried(var thing, real x, real y)
    signal dropped(bool put)
    property point from
    readonly property var home: Window.window?.transientParent ?? null
    cursorShape: carrying ? Qt.ClosedHandCursor : Qt.PointingHandCursor
    preventStealing: true
    onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); carrying = false }
    onPositionChanged: mouse => {
        if (!pressed || !thing) return
        if (Math.abs(mouse.x - from.x) + Math.abs(mouse.y - from.y) > 8) carrying = true
        if (!carrying) return
        // The timeline is in the main window, also when this is in a window of its own.
        const p = home ? home.contentItem.mapFromGlobal(mapToGlobal(mouse.x, mouse.y)) : mapToItem(null, mouse.x, mouse.y)
        ghost.at = p
        carried(thing, p.x, p.y)
    }
    onReleased: if (carrying) dropped(true)
    onCanceled: { if (carrying) dropped(false); carrying = false }
    // A drag that ends back on the card is not a click.
    signal chosen()
    onClicked: if (!carrying) chosen()
    onPressedChanged: if (!pressed) Qt.callLater(() => { root.carrying = false })
    Rectangle {
        id: ghost
        property point at
        parent: root.home ? root.home.contentItem.Overlay.overlay : root.Overlay.overlay
        visible: root.carrying && root.pressed
        x: at.x + 10; y: at.y + 8
        width: Math.min(190, label.implicitWidth + (image.visible ? 70 : 20)); height: 38; radius: 5
        color: Theme.clip; opacity: 0.9
        border { width: 1; color: Theme.accent }
        Image { id: image; visible: root.picture !== ""; x: 5; y: 5; width: 50; height: 28; source: root.picture; fillMode: Image.PreserveAspectCrop }
        Label { id: label; x: image.visible ? 62 : 10; width: parent.width - x - 8; height: parent.height; verticalAlignment: Text.AlignVCenter; text: root.words; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle }
    }
}
