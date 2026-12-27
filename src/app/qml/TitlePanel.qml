import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// The words, looks and place of the chosen title.
ColumnLayout {
    id: root
    readonly property int index: project.title
    readonly property var title: project.titles[index] ?? ({ text: "", font: "", size: 8, bold: false, italic: false, color: "white", align: 0, back: 0, fade: 0, seconds: 4, x: 0.5, y: 0.5 })
    function set(values) { project.setTitle(index, values) }
    spacing: 8

    component Heading: Label { color: Theme.text; font.bold: true; Layout.topMargin: 10 }
    component Choice: PushButton {
        property bool chosen
        highlighted: chosen
        Accessible.checked: chosen
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }

    ScrollView {
        Layout.fillWidth: true
        Layout.preferredHeight: 92
        TextArea {
            id: words
            Accessible.name: qsTr("Words of the title")
            placeholderText: qsTr("Type your title")
            wrapMode: TextArea.Wrap
            color: Theme.text
            font.pixelSize: 15
            padding: 10
            background: Rectangle { color: Theme.window; radius: 6; border { width: words.activeFocus ? 2 : 1; color: words.activeFocus ? Theme.accent : Theme.line } }
            // Typing changes the title. Undo, or another title, changes the words here.
            readonly property string theirs: root.title.text
            readonly property int which: root.index
            onTheirsChanged: if (text !== theirs) text = theirs
            onWhichChanged: { text = theirs; if (which >= 0) { selectAll(); forceActiveFocus() } }
            onTextChanged: if (root.index >= 0 && text !== theirs) root.set({ text: text })
            Component.onCompleted: text = theirs
        }
    }

    Heading { text: qsTr("Ready-made places"); Layout.topMargin: 4 }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Choice { text: qsTr("Middle"); onClicked: root.set({ x: 0.5, y: 0.5, align: 0, size: 10, back: 1 }) }
        Choice { text: qsTr("Name"); onClicked: root.set({ x: 0.05, y: 0.84, align: -1, size: 5.5, back: 2 }) }
        Choice { text: qsTr("Caption"); onClicked: root.set({ x: 0.5, y: 0.9, align: 0, size: 4.5, back: 1 }) }
    }
    Label { text: qsTr("Or drag the title in the picture."); color: Theme.quiet; font.pixelSize: 12 }

    Heading { text: qsTr("Letters") }
    ComboBox {
        id: families
        Accessible.name: qsTr("Font")
        readonly property var all: Qt.fontFamilies()
        model: [qsTr("Standard font")].concat(all)
        currentIndex: root.title.font ? all.indexOf(root.title.font) + 1 : 0
        displayText: root.title.font || qsTr("Standard font")
        onActivated: index => { root.set({ font: index ? all[index - 1] : "" }); currentIndex = Qt.binding(() => root.title.font ? all.indexOf(root.title.font) + 1 : 0) }
        popup.height: 320
        Layout.fillWidth: true; Layout.preferredHeight: 34
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Choice { text: qsTr("Bold"); chosen: root.title.bold; onClicked: root.set({ bold: !chosen }) }
        Choice { text: qsTr("Italic"); chosen: root.title.italic; onClicked: root.set({ italic: !chosen }) }
    }
    LabelledSlider { label: qsTr("Size"); unit: "%"; decimals: 1; from: 2; to: 30; value: root.title.size; onMoved: v => root.set({ size: Math.round(v * 2) / 2 }); Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        spacing: 7
        Repeater {
            model: [["#ffffff", qsTr("White")], ["#000000", qsTr("Black")], ["#ffd24a", qsTr("Yellow")], ["#ff7a59", qsTr("Orange")], ["#6cc3ff", qsTr("Blue")], ["#8fe08a", qsTr("Green")]]
            AbstractButton {
                required property var modelData
                implicitWidth: 28; implicitHeight: 28
                checked: Qt.colorEqual(root.title.color, modelData[0])
                Accessible.name: modelData[1]
                onClicked: root.set({ color: modelData[0] })
                background: Rectangle { radius: 14; color: parent.modelData[0]; border { width: parent.checked ? 3 : 1; color: parent.checked ? Theme.accent : Theme.quiet } }
            }
        }
        PushButton { text: qsTr("Other…"); onClicked: { picker.selectedColor = root.title.color; picker.open() } Layout.fillWidth: true }
    }
    ColorDialog { id: picker; title: qsTr("Colour of the title"); onAccepted: root.set({ color: selectedColor }) }

    Heading { text: qsTr("Lines") }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Repeater {
            model: [[-1, qsTr("Left")], [0, qsTr("Centre")], [1, qsTr("Right")]]
            Choice { required property var modelData; text: modelData[1]; chosen: root.title.align === modelData[0]; onClicked: root.set({ align: modelData[0] }) }
        }
    }
    Heading { text: qsTr("Behind the words") }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Repeater {
            model: [qsTr("Nothing"), qsTr("Shadow"), qsTr("Box"), qsTr("Outline")]
            Choice { required property var modelData; required property int index; text: modelData; chosen: root.title.back === index; onClicked: root.set({ back: index }) }
        }
    }
    Heading { text: qsTr("Time") }
    LabelledSlider { label: qsTr("Shows for"); unit: qsTr(" s"); decimals: 1; from: 0.5; to: Math.max(15, root.title.seconds); value: root.title.seconds; onMoved: v => root.set({ seconds: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
    LabelledSlider { label: qsTr("Fades in and out"); unit: qsTr(" s"); decimals: 1; from: 0; to: 3; value: root.title.fade; onMoved: v => root.set({ fade: Math.round(v * 10) / 10 }); Layout.fillWidth: true }
    PushButton { text: qsTr("Remove title"); onClicked: project.removeTitle(root.index); Layout.fillWidth: true; Layout.topMargin: 8 }
}
