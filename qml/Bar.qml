// what plays, at the bottom of the other pages
import QtQuick 2.0

Rectangle {
    id: bar
    property var p: app.play
    height: 78; color: "#1e1f20"
    Rectangle { width: parent.width * (bar.p && bar.p.dur > 0 ? app.ms / bar.p.dur : 0); height: 3; color: app.accent }
    MouseArea { objectName: "bar"; anchors.fill: parent; onClicked: app.go({ page: "player" }) }
    Cover { x: 10; y: 10; width: bar.p && bar.p.now.video ? 42 : 60; height: 60; path: bar.p ? bar.p.now.img : ""; icon: bar.p && bar.p.now.video ? "movie" : "music_note" }
    Column {
        x: 84; width: parent.width - 84 - 160; anchors.verticalCenter: parent.verticalCenter
        T { width: parent.width; font.pixelSize: 22; font.bold: true; text: bar.p ? bar.p.now.n : "" }
        T { width: parent.width; kind: "small"; font.pixelSize: 18; text: !bar.p ? "" : bar.p.state === "failed" ? bar.p.why : bar.p.now.g || bar.p.now.p }
    }
    Btn { objectName: "bar:toggle"; anchors.right: nxt.left; anchors.verticalCenter: parent.verticalCenter; kind: "icon"; iconSize: 42; icon: bar.p && bar.p.state === "paused" || bar.p && bar.p.state === "failed" ? "play_arrow" : "pause"; onClicked: app.send("act?what=toggle") }
    Btn { id: nxt; objectName: "bar:next"; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; kind: "icon"; iconSize: 40; icon: "skip_next"; on: bar.p !== null && (bar.p.at + 1 < bar.p.count || bar.p.repeat === 1); onClicked: app.send("act?what=next") }
}
