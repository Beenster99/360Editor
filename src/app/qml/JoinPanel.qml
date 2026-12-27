import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "."

// How the pictures of the two lenses are joined. Saved with the project.
ColumnLayout {
    id: root
    spacing: 8
    // project.setting() has no change signal of its own; naming the property that has one keeps these up to date.
    function setting(name, unused) { return project.setting(name, true) }
    Label { text: qsTr("Lens join"); color: Theme.text; font.bold: true }
    CheckBox {
        text: qsTr("Line up close objects")
        checked: root.setting("alignJoin", project.settingsVersion)
        onToggled: project.setSetting("alignJoin", checked)
    }
    CheckBox {
        text: qsTr("Even out brightness")
        checked: root.setting("evenJoin", project.settingsVersion)
        onToggled: project.setSetting("evenJoin", checked)
    }
}
