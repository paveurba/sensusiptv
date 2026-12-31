// search in all libraries
import QtQuick 2.0

Item {
    id: pg
    property string text: app.here.words || ""
    property bool half: app.tile
    property bool typing: !app.here.words
    property var hubs: []
    property string said: ""
    property int run: 0
    property bool gone: false
    Component.onDestruction: gone = true
    Component.onCompleted: if (text !== "") ask()
    function press(k) { text = k === "DEL" ? text.slice(0, -1) : text.length < 60 ? text + k : text; later.restart() }
    function ask() {
        var mine = ++run, w = text.replace(/^\s+|\s+$/g, "")
        app.here.words = text                     // for the way back to this page
        if (w.length < 2) { hubs = []; said = ""; return }
        app.request("GET", "search?q=" + encodeURIComponent(w), function (r) { if (!pg || pg.gone || mine !== pg.run) return; pg.hubs = r && r.ok ? r.hubs : []; pg.said = !r ? "No answer." : !r.ok ? r.error : r.hubs.length ? "" : "Nothing found." })
    }
    Timer { id: later; interval: 600; onTriggered: pg.ask() }
    Btn { objectName: "back"; x: 8; y: 6; kind: "icon"; icon: "arrow_back"; onClicked: app.back() }
    Rectangle {
        id: field
        x: 86; y: 8; width: parent.width - 86 - 16 - (done.visible ? done.width + 10 : 0); height: 62; radius: 31; color: "#1e1f20"; border.width: pg.typing ? 2 : 0; border.color: app.accent
        Ic { x: 18; anchors.verticalCenter: parent.verticalCenter; size: 30; name: "search"; opacity: 0.7 }
        Text { x: 60; width: parent.width - 80; anchors.verticalCenter: parent.verticalCenter; textFormat: Text.PlainText; elide: Text.ElideLeft; font.pixelSize: 27; color: pg.text === "" ? "#8e918f" : "#e3e3e3"; text: pg.text === "" ? "Films, series, music" : pg.text + (pg.typing ? "|" : "") }
        MouseArea { objectName: "field"; anchors.fill: parent; onClicked: pg.typing = true }
    }
    Btn { id: done; objectName: "done"; visible: pg.typing; anchors.right: parent.right; anchors.rightMargin: 14; y: 5; kind: "fill"; label: "Search"; on: pg.text.length > 1; onClicked: { pg.typing = false; later.stop(); pg.ask() } }
    ListView {
        id: rows
        visible: !pg.half || !pg.typing
        y: 82; width: parent.width; height: (pg.typing ? board.y : parent.height) - y - 6; clip: true; boundsBehavior: Flickable.StopAtBounds; spacing: 8
        model: pg.hubs
        delegate: Item {
            id: hub
            property var h: modelData
            property bool square: h.type === "artist" || h.type === "album" || h.type === "track" || h.type === "playlist"
            property int tall: 150
            width: rows.width; height: 36 + tall + 60
            T { x: 18; kind: "head"; font.pixelSize: 22; text: hub.h.name }
            ListView {
                y: 34; width: parent.width; height: hub.tall + 60; orientation: ListView.Horizontal; spacing: 14; boundsBehavior: Flickable.StopAtBounds
                model: hub.h.items
                header: Item { width: 18; height: 1 }
                delegate: Card { it: modelData; tall: hub.tall; wide: hub.square ? 150 : hub.h.type === "episode" ? 100 : 100; onChosen: app.open_(modelData, "") }
            }
        }
    }
    T { visible: rows.visible && pg.said !== ""; anchors.horizontalCenter: parent.horizontalCenter; y: 130; text: pg.said }
    Keys_ { id: board; visible: pg.typing; x: 14; width: parent.width - 28; high: pg.half ? Math.min(62, Math.floor((parent.height - 82 - 30) / 4)) : 64; anchors.bottom: parent.bottom; anchors.bottomMargin: 8; onPress: pg.press(key) }
}
