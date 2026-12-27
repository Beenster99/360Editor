import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import E360
import "."

// Makes the picture that stands for the video. `thumbnail` holds it and draws it.
Dialog {
    id: root
    signal helpWanted()
    readonly property var chosen: thumbnail.words[thumbnail.chosen] ?? null
    function set(values) { thumbnail.setWords(thumbnail.chosen, values) }
    function clock(s) { return Math.floor(s / 60) + ":" + (s % 60).toFixed(1).padStart(4, "0") }
    function localPath(url) { return decodeURIComponent(url.toString().replace(/^file:\/\/(\/(?=[A-Za-z]:))?/, "")) }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 24, 1320)
    height: Math.min(parent.height - 24, 860)
    modal: true
    closePolicy: Popup.CloseOnEscape
    padding: 16
    background: Rectangle { color: Theme.panel; border.color: Theme.line; radius: 6 }
    onAboutToShow: { player.pause(); thumbnail.active = true }
    onClosed: thumbnail.active = false
    Shortcut { sequence: "F1"; enabled: root.visible; onActivated: root.helpWanted() }
    Shortcut { sequences: [StandardKey.Undo]; enabled: root.visible && project.canUndo; onActivated: project.undo() }
    Shortcut { sequences: ["Ctrl+Y"]; enabled: root.visible && project.canRedo; onActivated: project.redo() }

    component Heading: Label { color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    component Choice: PushButton {
        property bool chosen
        highlighted: chosen
        Accessible.checked: chosen
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }

    FileDialog {
        id: saver
        title: qsTr("Save the thumbnail as")
        fileMode: FileDialog.SaveFile
        defaultSuffix: selectedNameFilter.index === 1 ? "png" : "jpg"
        nameFilters: [qsTr("JPG picture (*.jpg)"), qsTr("PNG picture (*.png)")]
        onAccepted: thumbnail.save(selectedFile)
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label { text: qsTr("Make a thumbnail"); color: Theme.text; font { pixelSize: 17; bold: true } }
            Label { text: qsTr("The picture people see before they play your video"); color: Theme.quiet; elide: Text.ElideRight; Layout.fillWidth: true; Layout.leftMargin: 8 }
            IconButton { symbol: "undo"; tip: qsTr("Undo"); enabled: project.canUndo; onClicked: project.undo() }
            IconButton { symbol: "redo"; tip: qsTr("Redo"); enabled: project.canRedo; onClicked: project.redo() }
        }
        RowLayout {
            spacing: 16
            Layout.fillWidth: true
            Layout.fillHeight: true

            // The picture, and choosing its moment.
            ColumnLayout {
                spacing: 8
                Layout.fillWidth: true
                Layout.fillHeight: true
                Item {
                    id: space
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    Rectangle {
                        id: frame
                        anchors.centerIn: parent
                        width: Math.min(parent.width, parent.height * 16 / 9); height: width * 9 / 16
                        color: "black"
                        PictureItem { anchors.fill: parent; picture: thumbnail.picture }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: !thumbnail.canTurn ? Qt.ArrowCursor : pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            property point last
                            onPressed: mouse => { frame.forceActiveFocus(); last = Qt.point(mouse.x, mouse.y) }
                            onPositionChanged: mouse => { thumbnail.turn((mouse.x - last.x) / height, (mouse.y - last.y) / height); last = Qt.point(mouse.x, mouse.y) }
                            onWheel: wheel => thumbnail.zoom(Math.pow(0.999, wheel.angleDelta.y))
                        }
                        // Words can be clicked and dragged. They are part of the picture already.
                        Repeater {
                            model: thumbnail.words.length
                            Rectangle {
                                id: words
                                required property int index
                                readonly property var title: thumbnail.words[index] ?? ({ box: Qt.rect(0, 0, 0, 0), x: 0, y: 0 })
                                property string label: qsTr("Words %1 in the picture").arg(index + 1)
                                x: title.box.x * frame.width; y: title.box.y * frame.height
                                width: title.box.width * frame.width; height: title.box.height * frame.height
                                color: "transparent"; radius: 3
                                border { width: thumbnail.chosen === index ? 2 : area.containsMouse ? 1 : 0; color: thumbnail.chosen === index ? Theme.accent : "white" }
                                MouseArea {
                                    id: area
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    preventStealing: true
                                    cursorShape: Qt.SizeAllCursor
                                    property point from
                                    property point was
                                    onPressed: mouse => { thumbnail.chosen = words.index; from = mapToItem(frame, mouse.x, mouse.y); was = Qt.point(words.title.x, words.title.y) }
                                    onPositionChanged: mouse => {
                                        if (!pressed) return
                                        const at = mapToItem(frame, mouse.x, mouse.y)
                                        if (Math.hypot(at.x - from.x, at.y - from.y) < 3 && was.x === words.title.x && was.y === words.title.y) return
                                        thumbnail.setWords(words.index, { x: was.x + (at.x - from.x) / frame.width, y: was.y + (at.y - from.y) / frame.height })
                                    }
                                }
                            }
                        }
                        // YouTube puts the length of the video here.
                        Rectangle {
                            anchors { right: parent.right; bottom: parent.bottom; margins: parent.width * 0.012 }
                            width: parent.width * 0.09; height: parent.height * 0.075; radius: 4
                            color: "#99000000"
                            Label { anchors.centerIn: parent; text: root.clock(project.timelineLength).split(".")[0]; color: "white"; font { pixelSize: Math.max(8, parent.height * 0.62); bold: true } }
                            HoverHandler { id: corner }
                            ToolTip { visible: corner.hovered; text: qsTr("YouTube shows the length of the video here. It is not in your picture.") }
                        }
                        Label { visible: thumbnail.error !== ""; anchors.centerIn: parent; width: parent.width * 0.8; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: thumbnail.error; color: Theme.warning }
                    }
                }
                RowLayout {
                    spacing: 4
                    IconButton { symbol: "previous"; tip: qsTr("One frame back"); onClicked: thumbnail.step(-1) }
                    SlimSlider {
                        id: moment
                        property string label: qsTr("Moment of the video")
                        Accessible.name: label
                        from: 0; to: Math.max(0.1, project.timelineLength)
                        value: thumbnail.time
                        onMoved: { const v = value; thumbnail.time = v; value = Qt.binding(() => thumbnail.time) }
                        Layout.fillWidth: true
                    }
                    IconButton { symbol: "next"; tip: qsTr("One frame on"); onClicked: thumbnail.step(1) }
                    Label { text: root.clock(thumbnail.time); color: Theme.text; font.features: { "tnum": 1 } }
                    IconButton { text: qsTr("Reset the view"); tip: qsTr("Back to the view your video has at this moment"); enabled: thumbnail.turned; onClicked: thumbnail.resetView() }
                }
                RowLayout {
                    spacing: 16
                    ColumnLayout {
                        spacing: 4
                        Label {
                            text: thumbnail.searched < 1 ? qsTr("Looking for good moments…  %1%").arg(Math.floor(thumbnail.searched * 100)) : thumbnail.suggestions.length ? qsTr("Good moments in your video") : qsTr("Choose a moment with the slider above")
                            color: Theme.quiet; font.pixelSize: 12
                        }
                        ListView {
                            orientation: ListView.Horizontal
                            spacing: 8
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: thumbnail.suggestions.length
                            Layout.fillWidth: true
                            Layout.preferredHeight: 76
                            ScrollBar.horizontal: ScrollBar {}
                            delegate: AbstractButton {
                                id: moment_
                                required property int index
                                readonly property var idea: thumbnail.suggestions[index] ?? ({ time: 0 })
                                property string tip: qsTr("Good moment %1").arg(index + 1)
                                width: 124; height: 70
                                Accessible.name: tip
                                onClicked: thumbnail.time = idea.time
                                contentItem: PictureItem { Binding on picture { when: !!moment_.idea.picture; value: moment_.idea.picture } }
                                padding: 2
                                background: Rectangle { color: "black"; radius: 3; border { width: moment_.hovered || moment_.visualFocus || Math.abs(thumbnail.time - moment_.idea.time) < 0.01 ? 2 : 0; color: Theme.accent } }
                                Label { anchors { right: parent.right; bottom: parent.bottom; margins: 5 } text: root.clock(moment_.idea.time).split(".")[0]; color: "white"; font.pixelSize: 11; padding: 2; background: Rectangle { color: "#99000000"; radius: 2 } }
                            }
                        }
                    }
                    ColumnLayout {
                        spacing: 4
                        Label { text: qsTr("As small as on a phone"); color: Theme.quiet; font.pixelSize: 12 }
                        PictureItem { picture: thumbnail.picture; Layout.preferredWidth: 135; Layout.preferredHeight: 76 }
                    }
                }
            }

            // Its looks.
            ScrollView {
                id: side
                Layout.preferredWidth: 300
                Layout.fillHeight: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    width: side.availableWidth - 12
                    spacing: 8
                    Heading { text: qsTr("Styles"); Layout.topMargin: 0 }
                    Flow {
                        spacing: 6
                        Layout.fillWidth: true
                        Repeater {
                            model: thumbnail.styles
                            Row {
                                required property var modelData
                                required property int index
                                PushButton { text: modelData.name; onClicked: thumbnail.useStyle(index) }
                                IconButton { visible: modelData.own; symbol: "clear"; symbolSize: 14; tip: qsTr("Forget the style %1").arg(modelData.name); onClicked: thumbnail.removeStyle(index) }
                            }
                        }
                        IconButton { symbol: "add"; text: qsTr("Keep these looks"); tip: qsTr("Save the words, places and effects as a style for your next videos"); onClicked: { styleName.visible = true; styleName.forceActiveFocus() } }
                    }
                    TextField {
                        id: styleName
                        visible: false
                        placeholderText: qsTr("Name of the style, then Enter")
                        Accessible.name: placeholderText
                        color: Theme.text
                        background: Rectangle { color: Theme.window; radius: 6; border { width: styleName.activeFocus ? 2 : 1; color: styleName.activeFocus ? Theme.accent : Theme.line } }
                        onAccepted: { thumbnail.saveStyle(text); clear(); visible = false }
                        Keys.onEscapePressed: { clear(); visible = false }
                        Layout.fillWidth: true
                    }

                    Heading { text: qsTr("Words") }
                    RowLayout {
                        spacing: 6
                        Repeater {
                            model: thumbnail.words.length
                            Choice { required property int index; text: qsTr("Words %1").arg(index + 1); chosen: thumbnail.chosen === index; onClicked: thumbnail.chosen = index }
                        }
                        PushButton { visible: thumbnail.words.length < 3; text: qsTr("Add words"); onClicked: thumbnail.addWords(); Layout.fillWidth: thumbnail.words.length === 0 }
                    }
                    ScrollView {
                        visible: root.chosen !== null
                        Layout.fillWidth: true
                        Layout.preferredHeight: 64
                        TextArea {
                            id: typed
                            Accessible.name: qsTr("Words on the thumbnail")
                            placeholderText: qsTr("Three or four words work best")
                            wrapMode: TextArea.Wrap
                            color: Theme.text
                            font.pixelSize: 15
                            background: Rectangle { color: Theme.window; radius: 6; border { width: typed.activeFocus ? 2 : 1; color: typed.activeFocus ? Theme.accent : Theme.line } }
                            // Typing changes the words. Undo, a style, or choosing others changes them here.
                            readonly property string theirs: root.chosen?.text ?? ""
                            readonly property int which: thumbnail.chosen
                            onTheirsChanged: if (text !== theirs) text = theirs
                            onWhichChanged: { text = theirs; if (which >= 0 && root.visible) { selectAll(); forceActiveFocus() } }
                            onTextChanged: if (which >= 0 && text !== theirs) root.set({ text: text })
                            Component.onCompleted: text = theirs
                        }
                    }
                    ColumnLayout {
                        visible: root.chosen !== null
                        spacing: 8
                        Layout.fillWidth: true
                        ComboBox {
                            Accessible.name: qsTr("Font")
                            readonly property var all: Qt.fontFamilies()
                            readonly property string family: root.chosen?.font ?? ""
                            model: [qsTr("Standard font")].concat(all)
                            currentIndex: family ? all.indexOf(family) + 1 : 0
                            displayText: family || qsTr("Standard font")
                            onActivated: index => { root.set({ font: index ? all[index - 1] : "" }); currentIndex = Qt.binding(() => family ? all.indexOf(family) + 1 : 0) }
                            popup.height: 320
                            Layout.fillWidth: true; Layout.preferredHeight: 34
                        }
                        RowLayout {
                            spacing: 6
                            Choice { text: qsTr("Bold"); chosen: root.chosen?.bold ?? false; onClicked: root.set({ bold: !chosen }) }
                            Choice { text: qsTr("Italic"); chosen: root.chosen?.italic ?? false; onClicked: root.set({ italic: !chosen }) }
                        }
                        LabelledSlider { label: qsTr("Size"); unit: "%"; from: 4; to: 40; value: root.chosen?.size ?? 10; onMoved: v => root.set({ size: Math.round(v) }); Layout.fillWidth: true }
                        RowLayout {
                            spacing: 6
                            Repeater {
                                model: [["#ffffff", qsTr("White")], ["#000000", qsTr("Black")], ["#ffd24a", qsTr("Yellow")], ["#ff4b3e", qsTr("Red")], ["#6cc3ff", qsTr("Blue")], ["#8fe08a", qsTr("Green")]]
                                AbstractButton {
                                    required property var modelData
                                    implicitWidth: 26; implicitHeight: 26
                                    checked: root.chosen !== null && Qt.colorEqual(root.chosen.color, modelData[0])
                                    Accessible.name: modelData[1]
                                    onClicked: root.set({ color: modelData[0] })
                                    background: Rectangle { radius: 13; color: parent.modelData[0]; border { width: parent.checked ? 3 : 1; color: parent.checked ? Theme.accent : Theme.quiet } }
                                }
                            }
                            PushButton { text: qsTr("Other…"); onClicked: { picker.selectedColor = root.chosen.color; picker.open() } Layout.fillWidth: true }
                        }
                        ColorDialog { id: picker; title: qsTr("Colour of the words"); onAccepted: root.set({ color: selectedColor }) }
                        GridLayout {
                            columns: 2; columnSpacing: 6; rowSpacing: 6
                            Repeater {
                                model: [[3, qsTr("Outline")], [1, qsTr("Shadow")], [2, qsTr("Box")], [0, qsTr("Plain")]]
                                Choice { required property var modelData; text: modelData[1]; chosen: root.chosen?.back === modelData[0]; onClicked: root.set({ back: modelData[0] }) }
                            }
                        }
                        PushButton { text: qsTr("Remove these words"); onClicked: thumbnail.removeWords(thumbnail.chosen); Layout.fillWidth: true }
                    }

                    Heading { text: qsTr("Picture") }
                    LabelledSlider { label: qsTr("Stronger colours"); unit: "%"; from: 0; to: 100; value: thumbnail.pop * 100; onMoved: v => thumbnail.pop = Math.round(v) / 100; Layout.fillWidth: true }
                    Repeater {
                        model: [["sharpen", qsTr("Sharpen")], ["vignette", qsTr("Darker corners")], ["softEdges", qsTr("Soft edges")], ["glow", qsTr("Glow")]]
                        LabelledSlider {
                            required property var modelData
                            label: modelData[1]
                            unit: "%"; from: 0; to: 100
                            value: { thumbnail.version; return thumbnail.effect(modelData[0]) * 100 }
                            onMoved: v => thumbnail.setEffect(modelData[0], Math.round(v) / 100)
                            Layout.fillWidth: true
                        }
                    }
                }
            }
        }
        RowLayout {
            spacing: 8
            Label {
                readonly property bool done: thumbnail.saved.toString() !== ""
                text: thumbnail.saving ? qsTr("Saving at 3840 × 2160…") : thumbnail.saveProblem || (done ? qsTr("Saved: %1").arg(root.localPath(thumbnail.saved)) : "")
                color: thumbnail.saveProblem ? Theme.warning : Theme.text
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            PushButton { visible: thumbnail.saved.toString() !== ""; text: qsTr("Open folder"); onClicked: Qt.openUrlExternally(thumbnail.saved.toString().replace(/\/[^\/]*$/, "")) }
            PushButton { text: qsTr("Close"); onClicked: root.close() }
            PushButton { text: qsTr("Save picture…"); highlighted: true; enabled: !thumbnail.saving; onClicked: { saver.selectedFile = thumbnail.suggestedFile(); saver.open() } }
        }
    }
}
