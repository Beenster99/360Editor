import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// What is said, as a text to cut the video by, and the captions made from it.
ColumnLayout {
    id: root
    signal subtitlesWanted()
    property bool styling: false     // the captions show instead of the text
    property bool correcting: false
    // What is selected in the text; see Transcript::words.
    property var chosen: ({})
    readonly property bool some: chosen.count > 0
    readonly property var look: project.captions
    readonly property var files: transcript.files
    readonly property bool asking: !styling || transcript.captionCount === 0
    spacing: 8

    component Quiet: Label { color: Theme.quiet; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Heading: Label { color: Theme.text; font.bold: true; Layout.topMargin: 8 }
    component Choice: PushButton {
        property bool chosen
        highlighted: chosen
        Accessible.checked: chosen
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }
    function choose() { chosen = words.selectedText ? transcript.words(words.selectionStart, words.selectionEnd) : ({}); correcting = false }
    function cut() {
        if (!some || project.previewing) return
        const at = chosen.from
        transcript.cut(chosen.first, chosen.last)
        words.cursorPosition = Math.min(at, words.length)
        choose()
    }

    RowLayout {
        Layout.fillWidth: true
        Choice { text: qsTr("Transcript"); chosen: !root.styling; onClicked: root.styling = false }
        Choice { text: qsTr("Captions"); chosen: root.styling; onClicked: root.styling = true }
    }

    // First of all, the files of the speech reader.
    ColumnLayout {
        visible: !root.files.ready && root.asking
        Layout.fillWidth: true
        spacing: 8
        Quiet { text: qsTr("To write down what is said, 360Editor needs its speech reader: a download of %1 MB, once. After that it works without the internet, and your footage never leaves this computer. It understands English.").arg(root.files.megabytes) }
        ProgressBar { visible: root.files.fetching; value: root.files.progress; palette.dark: Theme.accent; Accessible.name: qsTr("Download progress"); Layout.fillWidth: true }
        Quiet { visible: root.files.fetching; text: qsTr("%1 of %2 MB").arg(Math.round(root.files.progress * root.files.megabytes)).arg(root.files.megabytes) }
        PushButton { text: root.files.fetching ? qsTr("Stop the download") : qsTr("Download the speech reader"); highlighted: !root.files.fetching; onClicked: root.files.fetching ? root.files.stop() : root.files.fetch(); Layout.fillWidth: true }
        Label { visible: text; text: root.files.problem; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
    }
    ColumnLayout {
        visible: root.files.ready && root.asking && (transcript.running || transcript.unread > 0)
        Layout.fillWidth: true
        spacing: 8
        Quiet { visible: !transcript.running; text: transcript.clips > 1 ? qsTr("%1 of %2 clips have not been listened to yet.").arg(transcript.unread).arg(transcript.clips) : qsTr("This clip has not been listened to yet.") }
        Quiet { visible: transcript.running; text: qsTr("Writing down what is said… You can go on editing.") }
        ProgressBar { visible: transcript.running; value: transcript.progress; palette.dark: Theme.accent; Accessible.name: qsTr("Writing progress"); Layout.fillWidth: true }
        PushButton { text: transcript.running ? qsTr("Stop writing") : qsTr("Write down what is said"); highlighted: !transcript.running; onClicked: transcript.running ? transcript.stop() : transcript.listen(); Layout.fillWidth: true }
    }
    Label { visible: text; text: transcript.message; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }

    // The transcript.
    Quiet { visible: !root.styling && transcript.unread === 0 && !transcript.running && transcript.count === 0; text: qsTr("Nobody says anything here that could be understood.") }
    ScrollView {
        id: scroller
        visible: !root.styling && transcript.count > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 60
        TextArea {
            id: words
            Accessible.name: qsTr("What is said")
            property string label: qsTr("What is said")
            text: transcript.text
            readOnly: true
            selectByMouse: true
            persistentSelection: true
            wrapMode: TextArea.Wrap
            color: Theme.text
            selectionColor: Theme.accent
            selectedTextColor: "white"
            font.pixelSize: 14
            padding: 10
            background: Rectangle { color: Theme.window; radius: 6; border { width: 1; color: words.activeFocus ? Theme.accent : Theme.line } }
            onTextChanged: root.choose()
            onSelectedTextChanged: root.choose()
            // A click goes to the word; dragging selects.
            onReleased: event => {
                if (selectedText) return
                const place = positionAt(event.x, event.y), at = transcript.words(place, place)
                if (at.count) transcript.goTo(at.first)
            }
            // Delete takes the words out, also where the menu has another use for that key.
            Keys.onShortcutOverride: event => event.accepted = event.key === Qt.Key_Delete && root.some
            Keys.onDeletePressed: root.cut()
            // The word that is being said.
            Rectangle {
                readonly property var now: { transcript.text; return transcript.current >= 0 ? transcript.word(transcript.current) : ({}) }
                readonly property rect at: { words.width; return now.count ? words.positionToRectangle(now.from) : Qt.rect(0, 0, 0, 0) }
                readonly property rect to: { words.width; return now.count ? words.positionToRectangle(now.to) : Qt.rect(0, 0, 0, 0) }
                visible: now.count === 1
                x: at.x; y: at.y + at.height - 1; width: Math.max(4, to.x - at.x); height: 2; radius: 1
                color: Theme.playhead
                // Keeps it in sight while playing.
                onYChanged: {
                    const view = scroller.contentItem
                    if (visible && player.playing && (y < view.contentY || y > view.contentY + view.height - 20)) view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, y - view.height / 3))
                }
            }
        }
    }
    ColumnLayout {
        visible: !root.styling && transcript.count > 0
        Layout.fillWidth: true
        spacing: 6
        Quiet {
            visible: !root.correcting
            font.pixelSize: 12
            text: !root.some ? qsTr("Click a word to go there. Drag over words to choose them.")
                : (root.chosen.count === 1 ? qsTr("1 word") : qsTr("%1 words").arg(root.chosen.count)) + ", " + qsTr("%1 s").arg((root.chosen.end - root.chosen.start).toFixed(1))
        }
        RowLayout {
            visible: !root.correcting
            Layout.fillWidth: true
            PushButton { visible: !project.previewing; text: qsTr("Cut from the video"); enabled: root.some; onClicked: root.cut(); Layout.fillWidth: true }
            PushButton { visible: project.previewing; text: qsTr("Mark this part"); enabled: root.some; onClicked: transcript.mark(root.chosen.first, root.chosen.last); Layout.fillWidth: true }
            PushButton { text: qsTr("Correct…"); enabled: root.some && root.chosen.together; onClicked: { fix.text = root.chosen.text; root.correcting = true; fix.selectAll(); fix.forceActiveFocus() } Layout.fillWidth: true }
        }
        TextField {
            id: fix
            visible: root.correcting
            Accessible.name: qsTr("The right words")
            property string label: qsTr("The right words")
            color: Theme.text
            font.pixelSize: 14
            background: Rectangle { color: Theme.window; radius: 6; border { width: fix.activeFocus ? 2 : 1; color: fix.activeFocus ? Theme.accent : Theme.line } }
            onAccepted: use()
            function use() { const w = root.chosen; root.correcting = false; transcript.correct(w.first, w.last, text) }
            Keys.onEscapePressed: root.correcting = false
            Layout.fillWidth: true
        }
        RowLayout {
            visible: root.correcting
            Layout.fillWidth: true
            PushButton { text: qsTr("Use these words"); highlighted: true; onClicked: fix.use(); Layout.fillWidth: true }
            PushButton { text: qsTr("Cancel"); onClicked: root.correcting = false }
        }
    }
    Item { visible: !root.styling && transcript.count === 0; Layout.fillHeight: true }

    // The captions.
    ScrollView {
        id: styles
        visible: root.styling
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: styles.availableWidth - 10  // room for the bar beside it
            spacing: 8
            Tick { text: qsTr("Show captions in the video"); checked: root.look.show; onToggled: project.setCaptions({ show: checked }) }
            Quiet { visible: project.previewing; text: qsTr("Captions show on the timeline, not on a clip by itself.") }
            Quiet { visible: !project.previewing && transcript.captionCount === 0; text: qsTr("There is nothing to show yet. Write down what is said first.") }
            Heading { text: qsTr("How much at once") }
            RowLayout {
                Layout.fillWidth: true
                Repeater {
                    model: [qsTr("Two lines"), qsTr("One line"), qsTr("Few words")]
                    Choice { required property int index; required property string modelData; text: modelData; chosen: root.look.amount === index; onClicked: project.setCaptions({ amount: index }) }
                }
            }
            LabelledSlider { label: qsTr("Size"); unit: "%"; decimals: 1; from: 2; to: 15; value: root.look.size; onMoved: v => project.setCaptions({ size: Math.round(v * 2) / 2 }); Layout.fillWidth: true }
            LabelledSlider { label: qsTr("Distance from the bottom"); unit: "%"; from: 0; to: 90; value: root.look.rise; onMoved: v => project.setCaptions({ rise: Math.round(v) }); Layout.fillWidth: true }
            Heading { text: qsTr("Behind the words") }
            RowLayout {
                Layout.fillWidth: true
                Repeater {
                    model: [qsTr("Nothing"), qsTr("Shadow"), qsTr("Box"), qsTr("Outline")]
                    Choice { required property int index; required property string modelData; text: modelData; chosen: root.look.back === index; onClicked: project.setCaptions({ back: index }) }
                }
            }
            Heading { text: qsTr("Letters") }
            ComboBox {
                Accessible.name: qsTr("Font of the captions")
                readonly property var all: Qt.fontFamilies()
                model: [qsTr("Standard font")].concat(all)
                currentIndex: root.look.font ? all.indexOf(root.look.font) + 1 : 0
                displayText: root.look.font || qsTr("Standard font")
                onActivated: index => { project.setCaptions({ font: index ? all[index - 1] : "" }); currentIndex = Qt.binding(() => root.look.font ? all.indexOf(root.look.font) + 1 : 0) }
                popup.height: 320
                Layout.fillWidth: true; Layout.preferredHeight: 34
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Choice { text: qsTr("Bold"); chosen: root.look.bold; onClicked: project.setCaptions({ bold: !chosen }) }
                Repeater {
                    model: [["#ffffff", qsTr("White")], ["#ffd24a", qsTr("Yellow")], ["#6cc3ff", qsTr("Blue")], ["#8fe08a", qsTr("Green")]]
                    AbstractButton {
                        required property var modelData
                        implicitWidth: 28; implicitHeight: 28
                        checked: Qt.colorEqual(root.look.color, modelData[0])
                        Accessible.name: modelData[1]
                        onClicked: project.setCaptions({ color: modelData[0] })
                        background: Rectangle { radius: 14; color: parent.modelData[0]; border { width: parent.checked ? 3 : 1; color: parent.checked ? Theme.accent : Theme.quiet } }
                    }
                }
            }
            Heading { text: qsTr("For YouTube and others") }
            Quiet { text: qsTr("A subtitle file goes beside the video, so that viewers can turn the words on and off.") }
            PushButton { text: qsTr("Save subtitles…"); enabled: transcript.captionCount > 0; onClicked: root.subtitlesWanted(); Layout.fillWidth: true }
        }
    }
}
