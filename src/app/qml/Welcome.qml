import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// Stands where the picture will be while there is none: ways to begin, or what went wrong.
ColumnLayout {
    id: root
    signal openWanted()
    signal newWanted()
    signal importWanted()
    signal findWanted()
    signal recentWanted(url file)
    signal helpWanted(string page)

    readonly property bool gone: player.error !== "" && project.clip !== ""  // one of the project's clips can't be shown

    spacing: Theme.gap
    Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: player.error ? Theme.warning : Theme.text
        font.pixelSize: player.error ? 16 : 20
        text: player.loading ? qsTr("Opening…") : player.error ? player.error : qsTr("Drop your clips here")
    }
    Label {
        Layout.fillWidth: true
        visible: !player.loading && !player.error
        horizontalAlignment: Text.AlignHCenter
        color: Theme.quiet
        text: qsTr("360 clips (.osv), ordinary video (.mp4, .mov) and photos")
    }
    RowLayout {
        visible: !player.loading
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 8
        spacing: 8
        PushButton { visible: root.gone; highlighted: true; text: qsTr("Find this clip"); onClicked: root.findWanted() }
        PushButton { visible: project.begun; highlighted: !root.gone; text: qsTr("Import clips"); onClicked: root.importWanted() }
        PushButton { visible: !project.begun; text: qsTr("New project"); onClicked: root.newWanted() }
        PushButton { visible: !project.begun; highlighted: true; text: qsTr("Open clips or a project"); onClicked: root.openWanted() }
    }
    IconButton {
        visible: !player.loading && !player.error && !project.begun
        Layout.alignment: Qt.AlignHCenter
        symbol: "help"; text: qsTr("Your first video, step by step"); tip: qsTr("Opens a walkthrough in the help")
        onClicked: root.helpWanted("19-first-video")
    }
    ColumnLayout {
        visible: !player.loading && !project.begun && recent.projects.length > 0
        Layout.fillWidth: true
        Layout.topMargin: 20
        spacing: 2
        Label { text: qsTr("Recent projects"); color: Theme.quiet; font.pixelSize: 12; Layout.leftMargin: 12; Layout.bottomMargin: 4 }
        Repeater {
            model: recent.projects.slice(0, 5)
            AbstractButton {
                id: entry
                required property var modelData
                text: modelData.name
                Layout.fillWidth: true
                implicitHeight: 46
                onClicked: root.recentWanted(modelData.url)
                background: Rectangle {
                    radius: 6
                    color: entry.hovered ? Theme.raised : "transparent"
                    border { width: entry.visualFocus ? 2 : 0; color: Theme.accent }
                }
                contentItem: Column {
                    leftPadding: 12; rightPadding: 12; topPadding: 6
                    spacing: 2
                    Text { width: parent.width - 24; text: entry.modelData.name; color: Theme.text; font.pixelSize: 13; elide: Text.ElideRight }
                    Text { width: parent.width - 24; text: entry.modelData.folder; color: Theme.quiet; font.pixelSize: 11; elide: Text.ElideMiddle }
                }
            }
        }
    }
}
