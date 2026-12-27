import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The name of one chapter.
Popup {
    id: root
    property int index: -1
    readonly property var chapter: project.chapters[index] ?? null
    onChapterChanged: if (!chapter) close()
    onOpened: { name.text = chapter?.name ?? ""; name.selectAll(); name.forceActiveFocus() }

    focus: true
    padding: 14
    width: 280
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 8 }
    contentItem: ColumnLayout {
        spacing: 8
        Label { text: qsTr("Chapter %1").arg(root.index + 1); color: Theme.text; font.bold: true }
        TextField {
            id: name
            Accessible.name: qsTr("Name of the chapter")
            placeholderText: qsTr("Name of the chapter")
            color: Theme.text
            background: Rectangle { color: Theme.window; radius: 6; border { width: name.activeFocus ? 2 : 1; color: name.activeFocus ? Theme.accent : Theme.line } }
            onTextEdited: project.setChapter(root.index, { name: text })
            onAccepted: root.close()
            Layout.fillWidth: true
        }
        Label { text: qsTr("It lasts until the next chapter. YouTube shows chapters in the description and along the video."); color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            PushButton { text: qsTr("Remove this chapter"); onClicked: { const i = root.index; root.close(); project.removeChapter(i) } }
            Item { Layout.fillWidth: true }
            PushButton { text: qsTr("Done"); highlighted: true; onClicked: root.close() }
        }
    }
}
