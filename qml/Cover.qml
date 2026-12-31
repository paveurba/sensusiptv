// the picture of a title: how far it was watched, and a mark when it was
import QtQuick 2.0

Rectangle {
    id: c
    property string path: ""
    property string icon: "movie"
    property real part: 0                         // watched, 0 to 1
    property bool seen: false
    color: "#1e1f20"
    Ic { anchors.centerIn: parent; name: c.icon; size: Math.min(64, parent.width / 2); opacity: 0.35; visible: pic.status !== Image.Ready }
    Image { id: pic; anchors.fill: parent; asynchronous: true; source: app.img(c.path, c.width, c.height); sourceSize.width: c.width; sourceSize.height: c.height }
    Rectangle { visible: c.seen; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6; width: 30; height: 30; radius: 15; color: "#d0131314"; Ic { anchors.centerIn: parent; size: 22; name: "check" } }
    Rectangle { visible: c.part > 0; anchors.bottom: parent.bottom; width: parent.width; height: 6; color: "#a0000000"; Rectangle { height: 6; width: parent.width * Math.min(1, c.part); color: app.accent } }
}
