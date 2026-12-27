import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The help: contents or what a search found on the left, the page on the right.
ApplicationWindow {
    id: root
    width: 980; height: 720
    minimumWidth: 640; minimumHeight: 400
    title: qsTr("Help")
    color: Theme.window
    property string page: "01-start"
    property var past: []     // where Back and Forward go: each {page, y}
    property var coming: []
    readonly property int number: help.pages.findIndex(p => p.id === page)

    // `where` is a page, or a page and one of its headings: 06-export#while-it-runs.
    function open(where) { search.clear(); if (where) go(where); show(); raise(); requestActivate() }
    function go(where) {
        const [id, anchor] = where.split("#")
        if (!help.pages.some(p => p.id === id)) return
        past = past.concat([{ page: page, y: paper.contentY }])
        coming = []
        turnTo(id)
        if (anchor) Qt.callLater(showAnchor, anchor)
    }
    function turnTo(id, y) {
        page = id
        paper.contentY = 0
        if (y) Qt.callLater(scrollTo, y)
    }
    function scrollTo(y) { paper.contentY = Math.max(0, Math.min(y, paper.contentHeight - paper.height)) }
    function showAnchor(anchor) {
        for (let i = 0; i < pieces.count; ++i)
            if (pieces.itemAt(i).modelData.anchor === anchor) { sheet.forceLayout(); scrollTo(sheet.y + pieces.itemAt(i).y - 12); return }
    }
    function back() {
        const to = past[past.length - 1]
        coming = coming.concat([{ page: page, y: paper.contentY }])
        past = past.slice(0, -1)
        turnTo(to.page, to.y)
    }
    function forward() {
        const to = coming[coming.length - 1]
        past = past.concat([{ page: page, y: paper.contentY }])
        coming = coming.slice(0, -1)
        turnTo(to.page, to.y)
    }

    Shortcut { sequence: "Escape"; onActivated: search.text ? search.clear() : root.close() }
    Shortcut { sequences: [StandardKey.Find]; onActivated: { search.forceActiveFocus(); search.selectAll() } }
    Shortcut { sequences: [StandardKey.Back]; enabled: root.past.length > 0; onActivated: root.back() }
    Shortcut { sequences: [StandardKey.Forward]; enabled: root.coming.length > 0; onActivated: root.forward() }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            color: Theme.panel
            Layout.fillHeight: true
            Layout.preferredWidth: 270
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.gap
                spacing: 8
                TextField {
                    id: search
                    property string label: qsTr("Search help")
                    Accessible.name: label
                    placeholderText: label
                    leftPadding: 10; rightPadding: 34
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    background: Rectangle { color: Theme.window; radius: 6; border { width: search.activeFocus ? 2 : 1; color: search.activeFocus ? Theme.accent : Theme.line } }
                    onTextChanged: list.positionViewAtBeginning()
                    onAccepted: if (list.found.length > 0) root.go(list.found[0].id + "#" + list.found[0].anchor)
                    IconButton { visible: search.text; anchors { right: parent.right; verticalCenter: parent.verticalCenter } implicitHeight: 30; symbolSize: 16; symbol: "clear"; tip: qsTr("Clear the search"); onClicked: search.clear() }
                }
                Label {
                    visible: search.text.trim() && list.found.length === 0
                    text: qsTr("Nothing found. Try one word, or another word for the same thing.")
                    color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true; Layout.margins: 6
                }
                ListView {
                    id: list
                    readonly property var found: help.search(search.text)
                    readonly property var contents: help.pages.reduce((all, p, i) => all.concat(i === 0 || p.group !== help.pages[i - 1].group ? [{ heading: p.group }, p] : [p]), [])
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    model: search.text.trim() ? found : contents
                    delegate: AbstractButton {
                        id: entry
                        required property var modelData
                        readonly property bool heading: modelData.heading !== undefined
                        readonly property bool here: modelData.id === root.page
                        width: ListView.view.width
                        enabled: !heading
                        text: heading ? modelData.heading : modelData.title
                        Accessible.role: heading ? Accessible.Heading : Accessible.Link
                        leftPadding: 10; rightPadding: 10
                        topPadding: heading ? 14 : 6; bottomPadding: heading ? 4 : 6
                        onClicked: root.go(modelData.id + (modelData.anchor ? "#" + modelData.anchor : ""))
                        background: Rectangle {
                            radius: 5
                            color: entry.here ? Theme.clip : entry.hovered && !entry.heading ? Theme.raised : "transparent"
                            border { width: entry.visualFocus ? 2 : 0; color: Theme.accent }
                        }
                        contentItem: Column {
                            spacing: 2
                            Text { width: parent.width; text: entry.text; color: entry.heading ? Theme.quiet : Theme.text; font { pixelSize: entry.heading ? 12 : 14; bold: entry.heading } wrapMode: Text.Wrap }
                            Text { visible: text; width: parent.width; text: entry.modelData.excerpt ?? ""; textFormat: Text.PlainText; color: entry.here ? Theme.text : Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight }
                        }
                    }
                }
            }
        }
        ColumnLayout {
            spacing: 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            RowLayout {
                Layout.margins: 6
                spacing: 2
                IconButton { symbol: "previous"; text: qsTr("Back"); tip: qsTr("The page you were on before"); enabled: root.past.length > 0; onClicked: root.back() }
                IconButton { symbol: "next"; tip: qsTr("Forward again"); enabled: root.coming.length > 0; onClicked: root.forward() }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.line }
            Flickable {
                id: paper
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: width
                contentHeight: sheet.height + 48
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                Column {
                    id: sheet
                    x: 28; y: 24
                    width: Math.min(paper.width - 56, 760)
                    spacing: 14
                    Repeater {
                        id: pieces
                        model: help.pieces(root.page)
                        Item {
                            required property var modelData
                            width: sheet.width
                            height: modelData.picture ? picture.height + about.height + 6 : words.height
                            Text {
                                id: words
                                visible: !parent.modelData.picture
                                width: parent.width
                                wrapMode: Text.Wrap
                                textFormat: Text.MarkdownText
                                color: Theme.text
                                font.pixelSize: 15
                                text: parent.modelData.text
                                onLinkActivated: link => link.startsWith("http") ? Qt.openUrlExternally(link) : root.go(link)
                                HoverHandler { cursorShape: words.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                            }
                            Image {
                                id: picture
                                visible: parent.modelData.picture
                                source: parent.modelData.picture
                                width: Math.min(parent.width, implicitWidth)
                                height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0
                                mipmap: true
                                Accessible.role: Accessible.Graphic
                                Accessible.name: parent.modelData.about
                            }
                            Text { id: about; visible: picture.visible; y: picture.height + 6; width: parent.width; text: parent.modelData.about; color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap }
                        }
                    }
                    RowLayout {
                        width: parent.width
                        spacing: 8
                        component Turn: PushButton {
                            property var to
                            visible: !!to
                            onClicked: root.go(to.id)
                        }
                        Turn { to: help.pages[root.number - 1]; text: "‹  " + (to?.title ?? "") }
                        Item { Layout.fillWidth: true }
                        Turn { to: help.pages[root.number + 1]; text: (to?.title ?? "") + "  ›" }
                    }
                }
            }
        }
    }
}
