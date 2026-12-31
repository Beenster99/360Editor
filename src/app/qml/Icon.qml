import QtQuick
import QtQuick.Shapes
import "."

// Line icons drawn on a 24 x 24 grid, so that they stay sharp at any screen scale.
Item {
    id: root
    property string name
    property color color: Theme.text
    readonly property var paths: ({
        undo: "M9 6 L4 11 L9 16 M4 11 H14 A5.5 5.5 0 0 1 14 20 H11",
        redo: "M15 6 L20 11 L15 16 M20 11 H10 A5.5 5.5 0 0 0 10 20 H13",
        play: "M8 5 L19 12 L8 19 Z",
        pause: "M8 5 V19 M16 5 V19",
        back: "M15 6 L7 12 L15 18 Z M18 6 V18",
        forward: "M9 6 L17 12 L9 18 Z M6 6 V18",
        start: "M18 6 L9 12 L18 18 Z M6 6 V18",
        end: "M6 6 L15 12 L6 18 Z M18 6 V18",
        volume: "M4 10 V14 H8 L13 18 V6 L8 10 Z M16 9 A4.5 4.5 0 0 1 16 15 M18.5 6.5 A8 8 0 0 1 18.5 17.5",
        muted: "M4 10 V14 H8 L13 18 V6 L8 10 Z M16.5 9.5 L21 14.5 M21 9.5 L16.5 14.5",
        keyAdd: "M10 7 L16 13 L10 19 L4 13 Z M19 3 V9 M16 6 H22",
        keyRemove: "M10 7 L16 13 L10 19 L4 13 Z M16 6 H22",
        previous: "M14 6 L8 12 L14 18",
        next: "M10 6 L16 12 L10 18",
        trimStart: "M10 4 H6 V20 H10 M20 12 H11 M14 8.5 L10.5 12 L14 15.5",
        trimEnd: "M14 4 H18 V20 H14 M4 12 H13 M10 8.5 L13.5 12 L10 15.5",
        clear: "M6 6 L18 18 M18 6 L6 18",
        zoomIn: "M11 5 A6 6 0 1 1 10.99 5 Z M15.5 15.5 L20 20 M8.5 11 H13.5 M11 8.5 V13.5",
        zoomOut: "M11 5 A6 6 0 1 1 10.99 5 Z M15.5 15.5 L20 20 M8.5 11 H13.5",
        fit: "M4 6 V18 M20 6 V18 M7 12 H17 M9.5 9.5 L7 12 L9.5 14.5 M14.5 9.5 L17 12 L14.5 14.5",
        view: "M12 4 A8 8 0 1 1 11.99 4 Z M4 12 H20 M12 4 A4 8 0 0 0 12 20 M12 4 A4 8 0 0 1 12 20",
        track: "M4 8 V4 H8 M16 4 H20 V8 M20 16 V20 H16 M8 20 H4 V16 M12 9 A3 3 0 1 1 11.99 9 Z",
        steady: "M3 12 H7 M17 12 H21 M7 12 A5 5 0 0 1 17 12 M9 12 H15 M12 12 V16",
        color: "M12 3 C12 3 6 10 6 14.5 A6 6 0 0 0 18 14.5 C18 10 12 3 12 3 Z M9.5 14.5 A2.5 2.5 0 0 0 12 17.5",
        effects: "M10 4 L11.8 9.2 L17 11 L11.8 12.8 L10 18 L8.2 12.8 L3 11 L8.2 9.2 Z M18.5 14.5 V20.5 M15.5 17.5 H21.5",
        highlight: "M12 4 L14.4 9.2 L20 9.9 L15.9 13.8 L17 19.4 L12 16.6 L7 19.4 L8.1 13.8 L4 9.9 L9.6 9.2 Z",
        clip: "M4 5 H20 V19 H4 Z M8 5 V19 M16 5 V19 M4 9.7 H8 M4 14.3 H8 M16 9.7 H20 M16 14.3 H20",
        "export": "M12 15 V4 M8 8 L12 4 L16 8 M5 14 V20 H19 V14",
        thumbnail: "M3 5 H21 V19 H3 Z M3 16 L8.5 10.5 L13 15 L15.5 12.5 L21 17.5 M16 8 A1.2 1.2 0 1 1 15.99 8 Z",
        publish: "M5 15 V20 H19 V15 M12 16 V4 M7.5 8.5 L12 4 L16.5 8.5 M3 15 H7 M17 15 H21",
        chapter: "M6 3 V21 M6 4 H18 L15 8 L18 12 H6",
        queue: "M4 6 H20 M4 12 H20 M4 18 H11 M15 15 L20 18 L15 21 Z",
        save: "M5 4 H16 L20 8 V20 H4 V4 Z M8 4 V9 H15 V4 M8 20 V14 H16 V20",
        shown: "M3 12 C6 7.5 9 6 12 6 C15 6 18 7.5 21 12 C18 16.5 15 18 12 18 C9 18 6 16.5 3 12 Z M12 9.2 A2.8 2.8 0 1 1 11.99 9.2 Z",
        hidden: "M3 12 C6 7.5 9 6 12 6 C15 6 18 7.5 21 12 C18 16.5 15 18 12 18 C9 18 6 16.5 3 12 Z M5 19 L19 5",
        locked: "M6 11 H18 V20 H6 Z M8.5 11 V8 A3.5 3.5 0 0 1 15.5 8 V11 M12 14.5 V16.5",
        unlocked: "M6 11 H18 V20 H6 Z M8.5 11 V7 A3.5 3.5 0 0 1 15.3 6 M12 14.5 V16.5",
        same: "M4 4 H15 V15 H4 Z M19 9 V20 H8",
        add: "M12 5 V19 M5 12 H19",
        cut: "M12 4 V20 M4 7 H8.5 V17 H4 M20 7 H15.5 V17 H20",
        dissolve: "M4 6 H15 V18 H4 Z M9 6 V18 M9 6 H20 V18 H9",
        wipe: "M4 6 H20 V18 H4 Z M12 6 V18 M15 12 H18 M16.5 10.5 L18 12 L16.5 13.5",
        fade: "M4 18 L20 6 V18 Z",
        music: "M9 18 V6 L19 4 V16 M9 18 A2.5 2.5 0 1 1 8.9 16.6 M19 16 A2.5 2.5 0 1 1 18.9 14.6",
        sound: "M4 10 V14 H8 L13 18 V6 L8 10 Z M16 9 A4.5 4.5 0 0 1 16 15",
        speech: "M4 5 H20 V16 H12 L8 20 V16 H4 Z M8 9 H16 M8 12 H13",
        gps: "M12 21 C12 21 5 14.5 5 9.5 A7 7 0 0 1 19 9.5 C19 14.5 12 21 12 21 Z M12 7 A2.5 2.5 0 1 1 11.99 7 Z",
        title: "M5 7 V4 H19 V7 M12 4 V20 M9 20 H15",
        split: "M12 4 V20 M8.5 8 L4.5 12 L8.5 16 M15.5 8 L19.5 12 L15.5 16",
        razor: "M9.2 8.4 L19 18 M9.2 15.6 L19 6 M7 3.5 A3 3 0 1 1 6.99 3.5 Z M7 14.5 A3 3 0 1 1 6.99 14.5 Z",
        pointer: "M6 3 L18.5 12.5 L12.5 13.3 L9.5 19 Z",
        remove: "M5 7 H19 M9 7 V4 H15 V7 M7 7 L8 20 H16 L17 7 M10.5 11 V16 M13.5 11 V16",
        curve: "M4 18 C13 18 11 6 20 6 M4 18 H4.01 M20 6 H20.01",
        tick: "M6 12.5 L10.5 17 L18 8",
        ai: "M11 4 L13 10 L19 12 L13 14 L11 20 L9 14 L3 12 L9 10 Z M19 3 V8 M16.5 5.5 H21.5",
        filter: "M4 5 H20 L14 12.5 V19 L10 17 V12.5 Z",
        sort: "M7 5 V19 M4 16 L7 19 L10 16 M13 6 H20 M13 12 H18 M13 18 H16",
        grid: "M4 4 H10.5 V10.5 H4 Z M13.5 4 H20 V10.5 H13.5 Z M4 13.5 H10.5 V20 H4 Z M13.5 13.5 H20 V20 H13.5 Z",
        list: "M4 6 H4.01 M4 12 H4.01 M4 18 H4.01 M8 6 H20 M8 12 H20 M8 18 H20",
        settings: "M4 7 H11 M17 7 H20 M14 4.5 A2.5 2.5 0 1 1 13.99 4.5 Z M4 17 H7 M13 17 H20 M10 14.5 A2.5 2.5 0 1 1 9.99 14.5 Z",
        help: "M12 3.5 A8.5 8.5 0 1 1 11.99 3.5 Z M9.5 9.5 A2.5 2.5 0 1 1 12 12 V13.8 M12 16.8 H12.01",
        more: "M5 12 H5.01 M12 12 H12.01 M19 12 H19.01",
        dock: "M4 5 H20 V19 H4 Z M10 5 V19 M17 12 H13 M15 10 L13 12 L15 14",
        transition: "M4 6 H20 V18 H4 Z M9 18 L15 6 M4 6 L9 18 M15 6 L20 18",
        open: "M3 19 V5 H9 L11 8 H20 V19 Z"
    })
    implicitWidth: 20; implicitHeight: 20
    Shape {
        width: 24; height: 24
        scale: root.width / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: root.color
            strokeWidth: 1.8
            fillColor: root.name === "play" ? root.color : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.paths[root.name] ?? "" }
        }
    }
}
