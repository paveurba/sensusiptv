// search by name
import QtQuick 2.0

Item {
    id: pg
    property string text: app.here.words || ""
    property bool half: app.tile
    property bool typing: !app.here.words
    function press(k) { text = k === "DEL" ? text.slice(0, -1) : text.length < 60 ? text + k : text; later.restart() }
    function ask() { app.here.words = text; rows.q = text.replace(/^\s+|\s+$/g, "") }
    Component.onCompleted: if (text !== "") ask()
    Timer { id: later; interval: 350; onTriggered: pg.ask() }
    Btn { objectName: "back"; x: 8; y: 6; kind: "icon"; icon: "arrow_back"; onClicked: app.back() }
    Rectangle {
        x: 86; y: 8; width: parent.width - 86 - 16 - (done.visible ? done.width + 10 : 0); height: 62; radius: 31; color: "#1e1f20"; border.width: pg.typing ? 2 : 0; border.color: app.accent
        Ic { x: 18; anchors.verticalCenter: parent.verticalCenter; size: 30; name: "search"; opacity: 0.7 }
        T { x: 60; width: parent.width - 80; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideLeft; font.pixelSize: 27; color: pg.text === "" ? "#8e918f" : "#e3e3e3"; text: pg.text === "" ? "Channel name" : pg.text + (pg.typing ? "|" : "") }
        MouseArea { objectName: "field"; anchors.fill: parent; onClicked: pg.typing = true }
    }
    Btn { id: done; objectName: "done"; visible: pg.typing; anchors.right: parent.right; anchors.rightMargin: 14; y: 5; kind: "fill"; label: "Search"; on: pg.text.length > 0; onClicked: { pg.typing = false; later.stop(); pg.ask() } }
    Rows { id: rows; ready: q !== ""; visible: !pg.half || !pg.typing; y: 82; width: parent.width; height: (pg.typing ? board.y : parent.height) - y - 6 }
    Keys_ { id: board; visible: pg.typing; x: 14; width: parent.width - 28; high: pg.half ? Math.min(62, Math.floor((parent.height - 82 - 30) / 4)) : 64; anchors.bottom: parent.bottom; anchors.bottomMargin: 8; onPress: pg.press(key) }
}
