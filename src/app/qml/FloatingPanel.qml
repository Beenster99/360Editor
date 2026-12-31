import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// A panel in a window of its own, for example on a second screen. Closing the window puts the panel back.
Window {
    id: root
    required property DockPanel panel
    property var place: null  // x, y, width and height, as they were left
    readonly property alias room: room
    signal backWanted()
    signal placed(var place)
    title: panel.title
    color: Theme.panel
    flags: Qt.Dialog
    minimumWidth: panel.least + 40; minimumHeight: 240
    width: 340; height: 520
    // Never on a screen that has gone.
    onPlaceChanged: put()
    Component.onCompleted: put()
    function put() {
        if (!place) return
        width = Math.max(minimumWidth, place.width); height = Math.max(minimumHeight, place.height)
        const seen = Application.screens.some(s => place.x + 60 > s.virtualX && place.x + 60 < s.virtualX + s.width && place.y + 20 > s.virtualY && place.y + 20 < s.virtualY + s.height)
        if (seen) { x = place.x; y = place.y }
    }
    onClosing: close => { close.accepted = false; backWanted() }
    onXChanged: moved.restart()
    onYChanged: moved.restart()
    onWidthChanged: moved.restart()
    onHeightChanged: moved.restart()
    Timer { id: moved; interval: 600; onTriggered: if (root.visible) root.placed({ x: root.x, y: root.y, width: root.width, height: root.height }) }

    // The usual keys work here too.
    Shortcut { sequence: "Space"; enabled: player.loaded; onActivated: project.togglePlay() }
    Shortcut { sequence: "Ctrl+Z"; enabled: project.canUndo; onActivated: project.undo() }
    Shortcut { sequence: "Ctrl+Y"; enabled: project.canRedo; onActivated: project.redo() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 2; Layout.leftMargin: 14
            Label { text: root.panel.title; color: Theme.text; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
            IconButton { visible: root.panel.helps; symbol: "help"; tip: qsTr("Help with this"); onClicked: root.panel.helpWanted() }
            IconButton { symbol: "dock"; text: qsTr("Put back"); tip: qsTr("Puts this panel back in the main window"); onClicked: root.backWanted() }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
        Item { id: room; Layout.fillWidth: true; Layout.fillHeight: true }
    }
}
