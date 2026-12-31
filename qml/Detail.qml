// a film or an episode
import QtQuick 2.0

Item {
    id: pg
    property var h: app.here
    property var it: h.of                         // what the list knew; the rest comes
    property bool half: app.tile
    property bool ep: it.t === "episode"
    property bool gone: false
    Component.onDestruction: gone = true
    Component.onCompleted: load()
    function load() { app.request("GET", "item?id=" + pg.h.of.k, function (r) { if (!pg || pg.gone) return; if (r && r.ok) pg.it = r.item; else app.say(r ? r.error : "No answer.") }) }
    // an episode goes on with the next ones of its show
    function start(ms) { app.start(it.k, ep ? (h.list !== "" ? h.list : it.gk ? "/library/metadata/" + it.gk + "/allLeaves" : "") : "", 0, ms) }
    Head { id: head; title: pg.ep ? pg.it.g || pg.it.n : pg.it.n; onBack: app.back() }
    Cover { id: pic; x: 20; y: head.height + 4; width: pg.half ? (pg.ep ? 260 : 150) : pg.ep ? 330 : 240; height: pg.ep ? width * 9 / 16 : width * 1.5; path: pg.it.img || ""; icon: pg.ep ? "tv" : "movie"; part: pg.it.o && pg.it.d ? pg.it.o / pg.it.d : 0; seen: app.seen(pg.it) }
    Column {
        id: facts
        x: pic.x + pic.width + 22; y: pic.y; width: parent.width - x - 20; spacing: 8
        T { visible: pg.ep; width: parent.width; kind: "head"; wrapMode: Text.Wrap; maximumLineCount: 2; text: pg.it.n }
        T { width: parent.width; kind: "small"; font.pixelSize: 21; wrapMode: Text.Wrap; maximumLineCount: 2
            text: [pg.ep && pg.it.pi ? "Season " + pg.it.pi + ", episode " + pg.it.i : "", pg.it.y ? String(pg.it.y) : "", pg.it.d ? app.length_(pg.it.d) : "", pg.it.rated || "", pg.it.score ? pg.it.score + " / 10" : ""].filter(function (x) { return x !== "" }).join("  ·  ") }
        T { visible: !pg.half && !!pg.it.genres; width: parent.width; kind: "small"; text: pg.it.genres || "" }
        T { visible: !pg.half && !!pg.it.by; width: parent.width; kind: "small"; text: "By " + (pg.it.by || "") }
        T { visible: !pg.half && !!pg.it.cast; width: parent.width; kind: "small"; wrapMode: Text.Wrap; maximumLineCount: 3; text: "With " + (pg.it.cast || "") }
    }
    Flow {
        id: buttons
        x: pg.half ? facts.x : 20; width: parent.width - x - 14; spacing: 10
        y: pg.half ? Math.max(facts.y + facts.height + 12, pic.y + pic.height - 68 - (pg.ep ? 0 : 0)) : Math.max(pic.y + pic.height, facts.y + facts.height) + 20
        Btn { objectName: "play"; kind: "fill"; label: pg.it.o ? "Resume at " + app.clock(pg.it.o) : "Play"; size_: pg.half ? 22 : 24; onClicked: pg.start(pg.it.o ? pg.it.o : 0) }
        Btn { objectName: "restart"; visible: !!pg.it.o; label: pg.half ? "Restart" : "From the start"; size_: pg.half ? 22 : 24; onClicked: pg.start(0) }
        Btn { objectName: "watched"; kind: pg.half ? "icon" : "soft"; icon: app.seen(pg.it) ? "visibility_off" : "visibility"; label: pg.half ? "" : app.seen(pg.it) ? "Not watched" : "Watched"
            onClicked: app.send("watched?id=" + pg.it.k + "&on=" + (app.seen(pg.it) ? 0 : 1), function (r) { if (pg && !pg.gone && r && r.ok) pg.load() }) }
    }
    Flickable {
        x: pg.half && !pg.ep ? facts.x : 20; y: pg.half ? Math.max(buttons.y + buttons.height, pg.ep ? pic.y + pic.height : 0) + 10 : buttons.y + buttons.height + 20; width: parent.width - x - 20; height: Math.max(0, parent.height - y - 8); clip: true
        contentWidth: width; contentHeight: about.height; flickableDirection: Flickable.VerticalFlick; boundsBehavior: Flickable.StopAtBounds
        T { id: about; width: parent.width; font.pixelSize: pg.half ? 20 : 23; lineHeight: 1.15; color: "#c4c7c5"; wrapMode: Text.Wrap; text: pg.it.about || "" }
    }
}
