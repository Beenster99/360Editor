import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// What an AI service can help with, using the person's own key: editing by describing, searching the clips, writing what goes
// with the video, and a voice-over. Shows in place of the settings of the clip.
ColumnLayout {
    id: root
    signal publishWanted()
    property string page: "edit"  // or search, write, voice, settings
    readonly property bool claudeNeeded: page !== "voice" && page !== "settings" && !ai.ready
    readonly property bool shown: visible
    onShownChanged: loadVoices()
    onPageChanged: { loadVoices(); scroller.contentItem.contentY = 0 }
    function loadVoices() { if (visible && page === "voice") voiceOver.load() }
    // Scrolls to what has just arrived, once it has its place.
    Timer {
        id: reveal
        property Item what
        interval: 60
        onTriggered: {
            const flick = scroller.contentItem
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, what.mapToItem(flick.contentItem, 0, 0).y - 4))
        }
    }
    Connections { target: wordEdit; function onArrived() { reveal.what = offers; reveal.restart() } }
    Connections { target: writer; function onArrived() { reveal.what = written; reveal.restart() } }
    function clock(s) { return Math.floor(s / 60) + ":" + String(Math.floor(s % 60)).padStart(2, "0") }
    spacing: 8

    component Quiet: Label { color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Heading: Label { color: Theme.text; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Warning: Label { visible: text; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Choice: PushButton {
        property bool chosen
        highlighted: chosen
        leftPadding: 4; rightPadding: 4
        Accessible.checked: chosen
        Layout.fillWidth: true
        Layout.preferredWidth: 1
    }
    component Box: Rectangle { property Item of; color: Theme.window; radius: 6; border { width: of.activeFocus ? 2 : 1; color: of.activeFocus ? Theme.accent : Theme.line } }
    component Words: ScrollView {
        id: words
        property string label
        property string example
        property alias typed: area.text
        property alias area: area
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Layout.fillWidth: true
        Layout.preferredHeight: 104
        TextArea {
            id: area
            property string label: words.label
            Accessible.name: words.label
            placeholderText: words.example
            wrapMode: TextArea.Wrap
            color: Theme.text
            font.pixelSize: 14
            padding: 10
            background: Box { of: area }
        }
    }
    component KeyLine: TextField {
        id: line
        property string label
        Accessible.name: label
        echoMode: TextInput.Password
        color: Theme.text
        background: Box { of: line }
        Layout.fillWidth: true
    }
    // What is going on, with a way to stop it. Without a number the bar only shows that something is.
    component Busy: ColumnLayout {
        property string doing
        property real done: -1
        signal stopWanted()
        spacing: 6
        Layout.fillWidth: true
        Quiet { text: parent.doing }
        ProgressBar { indeterminate: parent.done < 0; value: Math.max(0, parent.done); palette.dark: Theme.accent; Accessible.name: parent.doing; Layout.fillWidth: true }
        PushButton { text: qsTr("Stop"); onClicked: parent.stopWanted(); Layout.fillWidth: true }
    }
    component ClaudeKey: ColumnLayout {
        spacing: 8
        Layout.fillWidth: true
        KeyLine { id: claudeKey; label: qsTr("Your Claude key"); placeholderText: qsTr("Paste your key here"); onAccepted: { ai.useKey(text); clear() } }
        PushButton { text: ai.checking ? qsTr("Checking the key…") : qsTr("Connect"); highlighted: true; enabled: !ai.checking && claudeKey.text.trim() !== ""; onClicked: { ai.useKey(claudeKey.text); claudeKey.clear() } Layout.fillWidth: true }
        PushButton { text: qsTr("Get a key from Claude"); onClicked: Qt.openUrlExternally("https://platform.claude.com/settings/keys"); Layout.fillWidth: true }
        Quiet { text: qsTr("You pay Anthropic, the maker of Claude, for what you use, and you see the price before you ask. A monthly Claude plan does not include this.") }
    }
    component VoiceKey: ColumnLayout {
        spacing: 8
        Layout.fillWidth: true
        KeyLine { id: voiceKey; label: qsTr("Your ElevenLabs key"); placeholderText: qsTr("Paste your key here"); onAccepted: { voiceOver.useKey(text); clear() } }
        PushButton { text: voiceOver.running ? qsTr("Checking the key…") : qsTr("Connect ElevenLabs"); highlighted: true; enabled: !voiceOver.running && voiceKey.text.trim() !== ""; onClicked: { voiceOver.useKey(voiceKey.text); voiceKey.clear() } Layout.fillWidth: true }
        PushButton { text: qsTr("Get a key from ElevenLabs"); onClicked: Qt.openUrlExternally("https://elevenlabs.io/app/settings/api-keys"); Layout.fillWidth: true }
    }

    RowLayout {
        spacing: 4
        Layout.fillWidth: true
        Choice { text: qsTr("Edit"); chosen: root.page === "edit"; onClicked: root.page = "edit" }
        Choice { text: qsTr("Search"); chosen: root.page === "search"; onClicked: root.page = "search" }
        Choice { text: qsTr("Write"); chosen: root.page === "write"; onClicked: root.page = "write" }
        Choice { text: qsTr("Voice"); chosen: root.page === "voice"; onClicked: root.page = "voice" }
        IconButton { symbol: "settings"; tip: qsTr("Keys, model and cost"); checked: root.page === "settings"; onClicked: root.page = "settings" }
    }

    ScrollView {
        id: scroller
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Layout.fillWidth: true
        Layout.fillHeight: true
        ColumnLayout {
            width: scroller.availableWidth - 10  // room for the bar beside it
            spacing: 8

            // Before there is a key.
            ColumnLayout {
                visible: root.claudeNeeded
                spacing: 8
                Layout.fillWidth: true
                Heading { text: root.page === "edit" ? qsTr("Edit by saying what you want") : root.page === "search" ? qsTr("Find moments by describing them") : qsTr("Titles, descriptions and chapters") }
                Quiet { font.pixelSize: 13; text: root.page === "edit" ? qsTr("Say what the video should be, and get ordinary cuts, camera moves and titles that you can change by hand.") : root.page === "search" ? qsTr("Type “red tractor” or “where we stop for lunch”, and go straight to it.") : qsTr("From your video and a few words of yours, ready for the Publish screen.") }
                Quiet { font.pixelSize: 13; text: qsTr("This uses Claude, with a key of your own. Everything else in 360Editor works without it.") }
                ClaudeKey { visible: root.claudeNeeded }
                Warning { text: ai.problem }
            }

            // Editing by describing.
            ColumnLayout {
                visible: root.page === "edit" && ai.ready
                spacing: 8
                Layout.fillWidth: true
                Words { id: wish; label: qsTr("What should the video be?"); example: qsTr("For example: a one-minute film of the best bends, with me in the picture when I talk") }
                RowLayout {
                    visible: !wordEdit.running
                    Layout.fillWidth: true
                    PushButton { text: qsTr("Edit my video"); highlighted: true; enabled: wordEdit.ready && wish.typed.trim() !== ""; onClicked: wordEdit.ask(wish.typed); Layout.fillWidth: true }
                    PushButton { text: qsTr("Suggest three"); enabled: wordEdit.ready; ToolTip { text: qsTr("Three different edits to compare, with or without a wish of yours"); visible: parent.hovered; delay: 500 } onClicked: wordEdit.suggest(wish.typed); Layout.fillWidth: true }
                }
                Quiet {
                    visible: !wordEdit.running && root.visible
                    text: !visible ? "" : (wordEdit.speech ? qsTr("Sends %1 small pictures of your clips and what is said in them. About %2, or %3 for three.") : qsTr("Sends %1 small pictures of your clips. About %2, or %3 for three.")).arg(wordEdit.pictures).arg((project.settingsVersion, ai.model, ai.price(wordEdit.estimate(false)))).arg((project.settingsVersion, ai.model, ai.price(wordEdit.estimate(true))))
                }
                Busy { visible: wordEdit.running; doing: wordEdit.looking ? qsTr("Making small pictures of your clips…") : qsTr("Claude is thinking about your video. This can take a few minutes."); done: wordEdit.looking ? wordEdit.progress : -1; onStopWanted: wordEdit.stop() }
                Warning { text: wordEdit.message }
                Item { id: offers }
                Repeater {
                    model: wordEdit.edits
                    Rectangle {
                        id: card
                        required property var modelData
                        required property int index
                        readonly property bool used: wordEdit.current === index
                        color: Theme.window
                        radius: 6
                        border { width: used ? 2 : 1; color: used ? Theme.accent : Theme.line }
                        implicitHeight: inside.implicitHeight + 20
                        Layout.fillWidth: true
                        ColumnLayout {
                            id: inside
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 10 }
                            spacing: 6
                            Heading { text: card.modelData.name }
                            Quiet { text: root.clock(card.modelData.seconds) + ", " + (card.modelData.sections === 1 ? qsTr("1 section") : qsTr("%1 sections").arg(card.modelData.sections)) }
                            Label { text: card.modelData.summary; color: Theme.text; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
                            Warning { text: card.modelData.leftOut; font.pixelSize: 12 }
                            PushButton { text: card.used ? qsTr("This is your video now") : qsTr("Use %1").arg(card.modelData.name); enabled: !card.used && wordEdit.current !== -2 && !wordEdit.running; onClicked: wordEdit.use(card.index); Layout.fillWidth: true }
                        }
                    }
                }
                PushButton { visible: wordEdit.edits.length > 0; text: qsTr("Back to my own"); enabled: wordEdit.current >= 0 && !wordEdit.running; onClicked: wordEdit.use(-1); Layout.fillWidth: true }
                Quiet { visible: wordEdit.edits.length > 0 && !wordEdit.running; text: wordEdit.current === -2 ? qsTr("You have changed the video since. Undo that to compare again.") : qsTr("Play it, change it by hand, or ask for something else. That cost %1.").arg(ai.price(wordEdit.cost)) }
            }

            // Searching.
            ColumnLayout {
                visible: root.page === "search" && ai.ready
                spacing: 8
                Layout.fillWidth: true
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: what
                        property string label: qsTr("What to look for")
                        Accessible.name: label
                        placeholderText: qsTr("Red tractor, a lake on the left…")
                        color: Theme.text
                        background: Box { of: what }
                        onAccepted: sceneSearch.find(text)
                        Layout.fillWidth: true
                    }
                    PushButton { text: qsTr("Find"); highlighted: true; enabled: sceneSearch.ready && what.text.trim() !== ""; onClicked: sceneSearch.find(what.text) }
                }
                Quiet {
                    visible: !sceneSearch.running && root.visible
                    readonly property string price: visible ? (ai.model, sceneSearch.pictures, ai.price(sceneSearch.estimate())) : ""
                    text: !visible ? "" : sceneSearch.pictures > 0 ? qsTr("The first time, %1 small pictures of your clips are looked at. About %2. What is seen is kept on this computer, so later searches cost little.").arg(sceneSearch.pictures).arg(price) : qsTr("Your clips are known. A search costs about %1.").arg(price)
                }
                Busy { visible: sceneSearch.running; doing: sceneSearch.looking ? qsTr("Looking through your clips… You can go on editing.") : qsTr("Searching…"); done: sceneSearch.looking ? sceneSearch.progress : -1; onStopWanted: sceneSearch.stop() }
                Warning { text: sceneSearch.message; color: sceneSearch.failed ? Theme.warning : Theme.text }
                Repeater {
                    model: sceneSearch.found
                    Rectangle {
                        id: hit
                        required property var modelData
                        required property int index
                        color: Theme.window
                        radius: 6
                        implicitHeight: seen.implicitHeight + 16
                        Layout.fillWidth: true
                        RowLayout {
                            id: seen
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
                            spacing: 8
                            AbstractButton {
                                property string tip: qsTr("Show it in its clip")
                                Accessible.name: tip
                                ToolTip { text: parent.tip; visible: parent.hovered; delay: 500 }
                                implicitWidth: 112; implicitHeight: 63
                                Layout.alignment: Qt.AlignTop
                                onClicked: sceneSearch.show(hit.index)
                                background: Rectangle { color: "black"; border { width: parent.hovered || parent.visualFocus ? 2 : 0; color: Theme.accent } }
                                contentItem: Image { source: hit.modelData.picture; fillMode: Image.PreserveAspectFit; z: -1 }
                            }
                            ColumnLayout {
                                spacing: 2
                                Layout.fillWidth: true
                                Label { text: hit.modelData.why; color: Theme.text; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
                                Quiet { text: qsTr("%1 at %2").arg(hit.modelData.clip).arg(root.clock(hit.modelData.time)); wrapMode: Text.WrapAnywhere }
                                IconButton { symbol: "add"; symbolSize: 16; text: qsTr("Add to timeline"); tip: qsTr("%1 seconds of it, with the view turned to it").arg(Math.round(hit.modelData.end - hit.modelData.start)); onClicked: sceneSearch.add(hit.index); Layout.leftMargin: -8 }
                            }
                        }
                    }
                }
                Quiet { visible: sceneSearch.cost > 0 && !sceneSearch.running; text: qsTr("That cost %1.").arg(ai.price(sceneSearch.cost)) }
            }

            // Titles and the rest.
            ColumnLayout {
                visible: root.page === "write" && ai.ready
                spacing: 8
                Layout.fillWidth: true
                Words { id: about; label: qsTr("What is the video about?"); example: qsTr("Names help most: places, roads, people, your bike. Claude doesn't guess them.") }
                PushButton { visible: !writer.running; text: qsTr("Write title, description and chapters"); highlighted: !writer.written; enabled: writer.ready; onClicked: writer.write(about.typed); Layout.fillWidth: true }
                Quiet { visible: !writer.running && root.visible; text: !visible ? "" : qsTr("Sends %1 small pictures of your video, and what is said if you have a transcript. About %2.").arg(writer.pictures).arg((project.settingsVersion, ai.model, ai.price(writer.estimate()))) }
                Busy { visible: writer.running; doing: qsTr("Claude is looking at your video…"); onStopWanted: writer.stop() }
                Warning { text: writer.message }
                ColumnLayout {
                    id: written
                    visible: writer.written && !writer.running
                    property int title: 0
                    spacing: 8
                    Layout.fillWidth: true
                    Heading { text: qsTr("Choose a title") }
                    Repeater {
                        model: writer.titles
                        AbstractButton {
                            id: offer
                            required property string modelData
                            required property int index
                            text: modelData
                            checked: written.title === index
                            Accessible.role: Accessible.RadioButton
                            onClicked: written.title = checked ? -1 : index
                            padding: 8
                            Layout.fillWidth: true
                            contentItem: Label { text: offer.text; color: Theme.text; font.pixelSize: 13; wrapMode: Text.Wrap }
                            background: Rectangle { color: Theme.window; radius: 6; border { width: offer.checked || offer.visualFocus ? 2 : 1; color: offer.checked ? Theme.accent : Theme.line } }
                        }
                    }
                    Tick { id: withDescription; text: qsTr("Description"); checked: true; Layout.fillWidth: true }
                    Quiet { text: writer.description; opacity: withDescription.checked ? 1 : 0.5 }
                    Tick { id: withTags; text: qsTr("Tags"); checked: true; Layout.fillWidth: true }
                    Quiet { text: writer.tags; opacity: withTags.checked ? 1 : 0.5 }
                    Tick { id: withChapters; visible: writer.chapters.length > 0; text: project.chapters.length > 0 ? qsTr("Chapters, in place of yours") : qsTr("Chapters"); checked: true; Layout.fillWidth: true }
                    Repeater {
                        model: writer.chapters
                        Quiet { required property var modelData; text: root.clock(modelData.start) + "  " + modelData.name; opacity: withChapters.checked ? 1 : 0.5 }
                    }
                    PushButton { text: qsTr("Put these on the Publish screen"); highlighted: true; onClicked: { writer.use(written.title, withDescription.checked, withTags.checked, withChapters.checked); root.publishWanted() } Layout.fillWidth: true }
                    Quiet { text: qsTr("You can change every word there. That cost %1.").arg(ai.price(writer.cost)) }
                }
            }

            // The voice-over.
            ColumnLayout {
                visible: root.page === "voice"
                spacing: 8
                Layout.fillWidth: true
                Heading { visible: !voiceOver.ready; text: qsTr("A voice for your video") }
                Quiet { visible: !voiceOver.ready; font.pixelSize: 13; text: qsTr("ElevenLabs reads your words aloud, with a key of your own. The sound goes on the timeline like music.") }
                VoiceKey { visible: !voiceOver.ready }
                ColumnLayout {
                    visible: voiceOver.ready
                    spacing: 8
                    Layout.fillWidth: true
                    ComboBox {
                        id: voices
                        property string label: qsTr("Voice")
                        Accessible.name: label
                        model: voiceOver.voices
                        textRole: "name"
                        currentIndex: voiceOver.voice
                        onModelChanged: currentIndex = Qt.binding(() => voiceOver.voice)
                        onActivated: index => { voiceOver.voice = index; currentIndex = Qt.binding(() => voiceOver.voice) }
                        popup.height: 320
                        Layout.fillWidth: true; Layout.preferredHeight: 34
                    }
                    RowLayout {
                        readonly property var chosen: voiceOver.voices[voiceOver.voice] ?? ({ about: "", sample: "" })
                        Layout.fillWidth: true
                        Quiet { text: parent.chosen.about }
                        IconButton { visible: parent.chosen.sample !== ""; symbol: "play"; symbolSize: 16; tip: qsTr("Hear this voice, in your browser"); onClicked: Qt.openUrlExternally(parent.chosen.sample) }
                    }
                    Words { id: speech; label: qsTr("What should be said?"); example: qsTr("Type the words, or let Claude write them"); Layout.preferredHeight: 150 }
                    Quiet { text: qsTr("%1 of %2 letters. They count on your ElevenLabs plan.").arg(speech.typed.length.toLocaleString(Qt.locale(), "f", 0)).arg(voiceOver.mostLetters.toLocaleString(Qt.locale(), "f", 0)); color: speech.typed.length > voiceOver.mostLetters ? Theme.warning : Theme.quiet }
                    PushButton { visible: ai.ready && !writer.running; text: qsTr("Let Claude write it"); enabled: writer.ready; ToolTip { text: qsTr("From your video. What is in the box is taken as your notes."); visible: parent.hovered; delay: 500 } onClicked: writer.writeSpeech(speech.typed); Layout.fillWidth: true }
                    Busy { visible: writer.running; doing: qsTr("Claude is looking at your video…"); onStopWanted: writer.stop() }
                    Warning { text: writer.failed ? writer.message : "" }
                    PushButton { visible: !voiceOver.running; text: project.previewing ? qsTr("Speak at the start of the video") : qsTr("Speak from %1").arg(root.clock(project.now)); highlighted: true; enabled: project.sectionCount > 0 && speech.typed.trim() !== "" && speech.typed.length <= voiceOver.mostLetters && voiceOver.voices.length > 0; onClicked: voiceOver.speak(speech.typed); Layout.fillWidth: true }
                    Busy { visible: voiceOver.running; doing: qsTr("Waiting for ElevenLabs…"); onStopWanted: voiceOver.stop() }
                }
                Warning { text: voiceOver.message; color: voiceOver.failed ? Theme.warning : Theme.text }
                Connections { target: writer; function onSpoken(text) { speech.typed = text } }
            }

            // Keys, model and cost.
            ColumnLayout {
                visible: root.page === "settings"
                spacing: 8
                Layout.fillWidth: true
                Heading { text: qsTr("Claude") }
                ClaudeKey { visible: !ai.ready }
                RowLayout {
                    visible: ai.ready
                    Layout.fillWidth: true
                    Quiet { text: qsTr("Connected. Your key ends in %1.").arg(ai.keyEnd) }
                    PushButton { text: qsTr("Forget the key"); onClicked: ai.forgetKey() }
                }
                Warning { text: ai.problem }
                Repeater {
                    model: ai.models
                    AbstractButton {
                        id: kind
                        required property var modelData
                        required property int index
                        text: modelData.name
                        checked: ai.model === index
                        Accessible.role: Accessible.RadioButton
                        onClicked: ai.model = index
                        padding: 8
                        Layout.fillWidth: true
                        contentItem: ColumnLayout {
                            spacing: 2
                            Label { text: kind.text; color: Theme.text; font.pixelSize: 13; Layout.fillWidth: true }
                            Quiet { text: kind.modelData.about }
                        }
                        background: Rectangle { color: Theme.window; radius: 6; border { width: kind.checked || kind.visualFocus ? 2 : 1; color: kind.checked ? Theme.accent : Theme.line } }
                    }
                }
                Quiet { text: qsTr("Since you opened 360Editor: %1. The exact amount is on your Claude account.").arg(ai.price(ai.spent)) }
                Heading { text: qsTr("ElevenLabs"); Layout.topMargin: 10 }
                VoiceKey { visible: !voiceOver.ready }
                RowLayout {
                    visible: voiceOver.ready
                    Layout.fillWidth: true
                    Quiet { text: qsTr("Connected. Your key ends in %1.").arg(voiceOver.keyEnd) }
                    PushButton { text: qsTr("Forget this key"); onClicked: voiceOver.forgetKey() }
                }
                Warning { text: voiceOver.failed ? voiceOver.message : "" }
                Heading { text: qsTr("What leaves this computer"); Layout.topMargin: 10 }
                Quiet { text: qsTr("Only when you ask: small still pictures, the names and lengths of your clips, your titles, and the transcript if there is one. Never your video files or their sound. Your keys are kept in your Windows account, not in your projects.") }
            }
        }
    }
}
