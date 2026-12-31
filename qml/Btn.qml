// a button: "fill" the main one, "soft" the others, "icon" only a picture
import QtQuick 2.0

Rectangle {
    id: b
    property string label: ""
    property string icon: ""
    property string kind: "soft"
    property bool on: true
    property bool lit: false                      // a switch that is on
    property int size_: 24
    property int iconSize: 34
    signal clicked()
    width: kind === "icon" ? 68 : Math.max(110, row.width + 40); height: 68; radius: kind === "icon" ? width / 2 : 34
    opacity: on ? 1 : 0.35
    color: kind === "fill" ? (touch.pressed ? "#c9921a" : app.accent) : kind === "icon" ? (touch.pressed ? "#444746" : lit ? "#4a3a12" : "transparent") : touch.pressed ? "#5a5d5f" : lit ? "#4a3a12" : "#303134"
    Row {
        id: row
        anchors.centerIn: parent; spacing: 10
        Ic { name: b.icon; size: b.iconSize; visible: b.icon !== "" && b.kind !== "fill"; anchors.verticalCenter: parent.verticalCenter }
        Text { visible: b.label !== ""; text: b.label; textFormat: Text.PlainText; color: b.kind === "fill" ? app.inkOnAccent : "#e3e3e3"; font.pixelSize: b.size_; font.bold: true; anchors.verticalCenter: parent.verticalCenter }
    }
    MouseArea { id: touch; anchors.fill: parent; enabled: b.on; onClicked: b.clicked() }
}
