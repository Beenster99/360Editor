import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

ApplicationWindow {
    id: root
    width: 860; height: 640
    title: qsTr("Help")
    color: Theme.window
    property string page: "01-start"
    function open(id) { if (id) page = id; show(); raise(); requestActivate() }
    Shortcut { sequence: "Escape"; onActivated: root.close() }
    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            color: Theme.panel
            Layout.fillHeight: true
            Layout.preferredWidth: 230
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.gap
                TextField { id: search; placeholderText: qsTr("Search help"); Layout.fillWidth: true }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: { const found = help.search(search.text); return help.pages.filter(p => found.includes(p.id)) }
                    delegate: ItemDelegate {
                        required property var modelData
                        width: ListView.view.width
                        text: modelData.title
                        highlighted: modelData.id === root.page
                        palette.text: Theme.text
                        palette.highlightedText: Theme.text
                        palette.midlight: Theme.raised
                        palette.light: Theme.raised
                        onClicked: root.page = modelData.id
                    }
                }
            }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            // Margins are on the wrapper: Text draws table borders in the wrong place when it has padding.
            Item {
                width: parent.width
                implicitHeight: body.implicitHeight + 48
                Text {
                    id: body
                    anchors { fill: parent; margins: 24 }
                    wrapMode: Text.Wrap
                    textFormat: Text.MarkdownText
                    color: Theme.text
                    font.pixelSize: 15
                    text: help.text(root.page)
                    onLinkActivated: link => link.startsWith("http") ? Qt.openUrlExternally(link) : root.page = link
                }
            }
        }
    }
}
