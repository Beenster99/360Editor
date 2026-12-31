import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// The person's keys for the AI services, which model answers, what it has cost, and what is sent.
ColumnLayout {
    id: root
    spacing: 8

    component Quiet: Label { color: Theme.quiet; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Heading: Label { color: Theme.text; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Warning: Label { visible: text; color: Theme.warning; wrapMode: Text.Wrap; Layout.fillWidth: true }
    component Box: Rectangle { property Item of; color: Theme.window; radius: 6; border { width: of.activeFocus ? 2 : 1; color: of.activeFocus ? Theme.accent : Theme.line } }
    component KeyLine: TextField {
        id: line
        property string label
        Accessible.name: label
        echoMode: TextInput.Password
        color: Theme.text
        background: Box { of: line }
        Layout.fillWidth: true
    }
    component ClaudeKey: ColumnLayout {
        spacing: 8
        Layout.fillWidth: true
        KeyLine { id: claudeKey; label: qsTr("Your Claude key"); placeholderText: qsTr("Paste your key here"); onAccepted: { ai.useKey(text); clear() } }
        RowLayout {
            PushButton { text: ai.checking ? qsTr("Checking the key…") : qsTr("Connect"); highlighted: true; enabled: !ai.checking && claudeKey.text.trim() !== ""; onClicked: { ai.useKey(claudeKey.text); claudeKey.clear() } Layout.fillWidth: true; Layout.preferredWidth: 1 }
            PushButton { text: qsTr("Get a key from Claude"); onClicked: Qt.openUrlExternally("https://platform.claude.com/settings/keys"); Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
        Quiet { text: qsTr("You pay Anthropic, the maker of Claude, for what you use, and you see the price before you ask. A monthly Claude plan does not include this.") }
    }
    component VoiceKey: ColumnLayout {
        spacing: 8
        Layout.fillWidth: true
        KeyLine { id: voiceKey; label: qsTr("Your ElevenLabs key"); placeholderText: qsTr("Paste your key here"); onAccepted: { voiceOver.useKey(text); clear() } }
        RowLayout {
            PushButton { text: voiceOver.running ? qsTr("Checking the key…") : qsTr("Connect ElevenLabs"); highlighted: true; enabled: !voiceOver.running && voiceKey.text.trim() !== ""; onClicked: { voiceOver.useKey(voiceKey.text); voiceKey.clear() } Layout.fillWidth: true; Layout.preferredWidth: 1 }
            PushButton { text: qsTr("Get a key from ElevenLabs"); onClicked: Qt.openUrlExternally("https://elevenlabs.io/app/settings/api-keys"); Layout.fillWidth: true; Layout.preferredWidth: 1 }
        }
    }

    Heading { text: qsTr("Claude") }
    Quiet { text: qsTr("Edits by description, searches your clips, and writes titles and chapters.") }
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
    Quiet { text: qsTr("Reads your words aloud for a voice-over.") }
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
