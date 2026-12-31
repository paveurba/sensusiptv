// the address of the playlist
import QtQuick 2.0

Item {
    id: pg
    property string text: app.st && app.st.source !== "" ? app.st.source : "https://"
    property bool half: app.tile
    function press(k) { text = k === "DEL" ? text.slice(0, -1) : text.length < 900 ? text + k : text }
    Btn { objectName: "back"; x: 8; y: 6; kind: "icon"; icon: "arrow_back"; onClicked: app.back() }
    T { x: 88; width: ok_.x - 100; y: 26; kind: "head"; text: "Address of the playlist" }
    Btn { id: ok_; objectName: "save"; anchors.right: parent.right; anchors.rightMargin: 14; y: 5; kind: "fill"; label: "Save"; on: pg.text.length > 10; onClicked: app.send("source?url=" + encodeURIComponent(pg.text), function (r) { if (r && r.ok) app.home() }) }
    Rectangle {
        x: 16; y: 82; width: parent.width - 32; height: board.y - y - 10; radius: 16; color: "#1e1f20"; border.width: 2; border.color: app.accent; clip: true
        Text { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 16; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; font.pixelSize: pg.half ? 21 : 27; color: "#e3e3e3"; text: pg.text + "|" }
    }
    Keys_ { id: board; address: true; x: 14; width: parent.width - 28; high: pg.half ? 46 : 64; anchors.bottom: parent.bottom; anchors.bottomMargin: 8; onPress: pg.press(key) }
}
