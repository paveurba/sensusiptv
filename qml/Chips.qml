// some choices side by side, one of them chosen
import QtQuick 2.0

Row {
    id: c
    property string tag: ""
    property var names: []
    property int chosen: 0
    property int high: 60
    signal picked(int n)
    spacing: 8
    Repeater {
        model: c.names
        Rectangle {
            property bool on: index === c.chosen
            width: (c.width - 8 * (c.names.length - 1)) / c.names.length; height: c.high; radius: height / 2; color: on ? app.accent : tap.pressed ? "#5a5d5f" : "#303134"
            Text { anchors.centerIn: parent; text: modelData; color: parent.on ? app.inkOnAccent : "#e3e3e3"; font.pixelSize: 22; font.bold: parent.on }
            MouseArea { id: tap; objectName: c.tag + ":" + modelData; anchors.fill: parent; onClicked: c.picked(index) }
        }
    }
}
