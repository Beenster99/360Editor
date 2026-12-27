import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

ColumnLayout {
    spacing: 8
    Label { text: player.title; color: Theme.text; font.bold: true; elide: Text.ElideMiddle; Layout.fillWidth: true }
    Label { text: player.summary; color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true; Layout.bottomMargin: 8 }
    Tick {
        visible: player.hasProxy && !player.usingLight
        text: qsTr("Play the small preview file (.LRF)")
        checked: player.usingProxy
        onToggled: player.usingProxy = checked
    }
    Tick {
        visible: player.is360 && !player.photo
        text: qsTr("Swap front and back lenses")
        checked: player.lensSwapped
        onToggled: player.lensSwapped = checked
    }
    Tick { id: showDetails; text: qsTr("Show technical details") }
    TextEdit {
        visible: showDetails.checked
        Layout.fillWidth: true
        readOnly: true
        selectByMouse: true
        wrapMode: Text.Wrap
        color: Theme.quiet
        text: player.details.join("\n")
    }
}
