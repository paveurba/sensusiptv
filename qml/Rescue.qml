// shown when main.qml cannot be loaded on this unit (view/main.cpp), so that there is never just a black tile.
// It uses no other file and only the plainest items.
import QtQuick 2.0

Item {
    id: plane
    width: 768; height: 1024
    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 0
    property int safeHeight: 0
    property int touchY: 0
    property int layoutState: 0
    signal fullScreenAsked()
    signal command(int what, int value)
    signal picture(int px, int py, int pw, int ph)
    property int freeY: touchY > safeY && layoutState === 3 ? touchY : safeY
    Rectangle {
        x: plane.safeX; y: plane.safeY; color: "#131314"
        width: plane.safeWidth > 0 ? plane.safeWidth : plane.width
        height: plane.safeHeight > 0 ? plane.safeHeight : plane.height
    }
    Column {
        x: plane.safeX + 40; y: plane.freeY + 40; spacing: 24
        width: (plane.safeWidth > 0 ? plane.safeWidth : plane.width) - 80
        Text { text: "UpaTV"; color: "#e6e9ea"; font.pixelSize: 40 }
        Text { width: parent.width; wrapMode: Text.WordWrap; color: "#dfe9f3"; font.pixelSize: 28
               text: "Its screen does not work on this unit. Look for an update in Homebrew, or go back to the version before there. What went wrong is in this app's app.log; Homebrew can copy logs to a USB stick." }
    }
}
