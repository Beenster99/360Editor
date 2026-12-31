import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "."

// The person's YouTube channel: their key from Google, and signing in with it.
ColumnLayout {
    id: root
    signal helpWanted(string page)
    spacing: Theme.gap

    component Words: Label { color: Theme.text; wrapMode: Text.Wrap; Layout.fillWidth: true }
    FileDialog {
        id: keyPicker
        title: qsTr("Choose the key file from Google")
        nameFilters: [qsTr("Key files (*.json)")]
        onAccepted: youtube.useKeyFile(selectedFile)
    }

    ColumnLayout {
        visible: !youtube.hasKey
        spacing: 8
        Words { text: qsTr("To upload from here, you need a free key of your own from Google. You make it once, in about ten minutes. Until then, use Make the folder and upload it on YouTube yourself.") }
        RowLayout {
            spacing: 8
            PushButton { text: qsTr("How to make a key"); onClicked: root.helpWanted("27-upload#make-your-key") }
            PushButton { text: qsTr("Choose the key file…"); highlighted: true; onClicked: keyPicker.open() }
        }
    }
    ColumnLayout {
        visible: youtube.hasKey && !youtube.signedIn
        spacing: 8
        Words { text: youtube.signingIn ? qsTr("Your browser shows Google's page. Sign in there, then come back.") : qsTr("Your key is in place. Now sign in to Google in your browser. 360Editor never sees your password.") }
        RowLayout {
            spacing: 8
            PushButton { visible: !youtube.signingIn; text: qsTr("Sign in"); highlighted: true; onClicked: youtube.signIn() }
            PushButton { visible: youtube.signingIn; text: qsTr("Stop waiting"); onClicked: youtube.stopSigningIn() }
            PushButton { visible: !youtube.signingIn; text: qsTr("Use another key"); onClicked: youtube.forgetKey() }
        }
    }
    RowLayout {
        visible: youtube.signedIn
        spacing: 8
        Words { text: youtube.channel ? qsTr("Your channel: %1").arg(youtube.channel) : qsTr("You are signed in.") }
        PushButton { text: qsTr("Sign out"); onClicked: youtube.signOut() }
    }
    Words { visible: youtube.problem !== ""; text: youtube.problem; color: Theme.warning }
}
