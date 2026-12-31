import QtQuick

// A panel that the person can move about in the window. Workspace gives it its place.
Item {
    property string name     // under which its place is remembered: never change one
    property string title    // on its tab
    property string symbol   // an Icon, for where there is no room for the title
    property string shows    // what its button on a folded side says
    property string hides    // what the button that folds it away says
    property bool helps: false  // has a button for a help page, which says so with helpWanted
    signal helpWanted()
    property int least: 200  // how narrow it can be
    property bool available: true  // there is something to show
}
