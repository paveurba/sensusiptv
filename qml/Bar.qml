// what plays, at the bottom of the other pages
import QtQuick 2.0

Rectangle {
    id: bar
    property var p: app.play
    height: 78; color: "#1e1f20"
    MouseArea { objectName: "bar"; anchors.fill: parent; onClicked: app.go({ page: "player" }) }
    Ic { x: 22; anchors.verticalCenter: parent.verticalCenter; size: 42; name: "tv" }
    Column {
        x: 84; width: parent.width - 84 - 230; anchors.verticalCenter: parent.verticalCenter
        T { width: parent.width; font.pixelSize: 22; font.bold: true; text: bar.p ? bar.p.n : "" }
        T { width: parent.width; kind: "small"; font.pixelSize: 18; text: !bar.p ? "" : bar.p.state === "failed" ? bar.p.why : bar.p.g }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
        Btn { objectName: "bar:toggle"; kind: "icon"; iconSize: 42; icon: bar.p && (bar.p.state === "paused" || bar.p.state === "failed") ? "play_arrow" : "pause"; onClicked: app.send("act?what=toggle") }
        Btn { objectName: "bar:next"; kind: "icon"; iconSize: 40; icon: "skip_next"; on: bar.p !== null && bar.p.count > 1; onClicked: app.send("act?what=next") }
        Btn { objectName: "bar:stop"; kind: "icon"; iconSize: 38; icon: "close"; onClicked: app.send("act?what=stop") }
    }
}
