// any list of the server: a library, the seasons of a show, episodes, albums, songs, a playlist
import QtQuick 2.0

Item {
    id: pg
    property var h: app.here
    property bool half: app.tile
    property int tab: 0
    property bool az: true                        // by name, or the newest first
    property var tabs: !h.lib ? [] : h.kind === "artist" ? ["Artists", "Albums", "Genres"] : h.kind === "show" ? ["All", "Unwatched", "Collections", "Genres"] : ["All", "Unwatched", "Collections", "Genres"]
    property string look: h.look
    property string path: {
        if (!h.lib) return h.path
        var b = "/library/sections/" + h.lib, s = az ? "sort=titleSort" : "sort=addedAt:desc"
        if (h.kind === "artist") return tab === 0 ? b + "/all?" + s : tab === 1 ? b + "/all?type=9&" + s : b + "/genre"
        return tab === 0 ? b + "/all?" + s : tab === 1 ? b + "/all?unwatched=1&" + s : tab === 2 ? b + "/collections" : b + "/genre"
    }
    property bool plain: h.lib !== undefined && tab === tabs.length - 1        // genres: only names
    property bool rows: plain || look === "episodes" || look === "tracks"
    property int total: 0
    property string why: ""
    property bool loaded: false
    property var got: ({})                        // index -> title
    property var asked: ({})                      // page -> 1
    property int rev: 0                           // grows with each page that has come
    property int run: 0
    property bool gone: false
    Component.onDestruction: gone = true
    onPathChanged: fresh()
    Component.onCompleted: fresh()
    function fresh() { run++; got = {}; asked = {}; total = 0; loaded = false; why = ""; need(0) }
    function need(i) {
        var n = Math.floor(i / 60), mine = run
        if (asked[n]) return
        asked[n] = 1
        app.request("GET", "list?path=" + encodeURIComponent(path) + "&start=" + n * 60 + "&size=60", function (r) {
            if (!pg || pg.gone || mine !== pg.run) return
            pg.loaded = true
            if (!r || !r.ok) { delete pg.asked[n]; if (pg.total === 0) pg.why = r ? r.error : "No answer."; return }
            for (var k = 0; k < r.items.length; k++) pg.got[n * 60 + k] = r.items[k]
            pg.total = r.total < 60 && n === 0 ? r.items.length : r.total
            pg.rev++
        })
    }
    function at(i, r) { return got[i] || null }

    Head { id: head; title: pg.h.title; taken: pg.h.lib ? 90 : pg.h.of && pg.total ? (pg.half ? 180 : 20) : 20; onBack: app.back()
        Btn { objectName: "sort"; visible: pg.h.lib !== undefined && !pg.plain && !(pg.tab === 2 && pg.h.kind !== "artist"); anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; width: 70; height: 54; size_: 20; label: pg.az ? "A-Z" : "New"; onClicked: pg.az = !pg.az }
        Row { visible: pg.half && buttons.wanted; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 6
            Btn { objectName: "playall"; kind: "icon"; lit: true; icon: "play_arrow"; onClicked: pg.playAll(0) }
            Btn { objectName: "shuffleall"; kind: "icon"; icon: "shuffle"; onClicked: pg.playAll(1) } }
    }
    function playAll(shuffle) {
        var of = h.of
        if (of.t === "playlist") app.start("", path, shuffle)
        else if (of.t === "album") app.start("", path, shuffle)
        else if (of.t === "season" && shuffle) app.start("", path, 1)
        else app.start(of.k, "/library/metadata/" + of.k + "/allLeaves", shuffle)
    }
    Chips { id: chips; visible: pg.tabs.length > 0; x: 14; y: head.height; width: parent.width - 28; high: pg.half ? 48 : 56; names: pg.tabs; chosen: pg.tab; tag: "tab"; onPicked: pg.tab = n }
    Row {
        id: buttons
        property bool wanted: pg.h.of !== undefined && pg.total > 0 && (pg.h.of.t === "show" || pg.h.of.t === "season" || pg.h.of.t === "artist" || pg.h.of.t === "album" || pg.h.of.t === "playlist")
        visible: wanted && !pg.half; x: 18; y: head.height; spacing: 12
        Btn { objectName: "play"; kind: "fill"; label: "Play"; onClicked: pg.playAll(0) }
        Btn { objectName: "shuffle"; icon: "shuffle"; label: "Shuffle"; onClicked: pg.playAll(1) }
    }
    property int topY: head.height + (chips.visible ? chips.high + 12 : buttons.visible ? 82 : 0)

    GridView {
        id: grid
        property int columns: pg.look === "square" ? (pg.half ? 5 : 4) : pg.half ? 6 : 4
        visible: !pg.rows; x: 10; y: pg.topY; width: parent.width - 20; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds; cacheBuffer: 300
        cellWidth: Math.floor(width / columns); cellHeight: Math.round((cellWidth - 14) * (pg.look === "square" ? 1 : 1.5)) + 68
        model: pg.rows ? 0 : pg.total
        delegate: Item {
            width: grid.cellWidth; height: grid.cellHeight
            Component.onCompleted: pg.need(index)
            Card { x: 7; it: pg.at(index, pg.rev); wide: grid.cellWidth - 14; tall: Math.round(wide * (pg.look === "square" ? 1 : 1.5)); onChosen: app.open_(it, "") }
        }
    }
    ListView {
        id: list
        visible: pg.rows; y: pg.topY; width: parent.width; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds; cacheBuffer: 300
        model: pg.rows ? pg.total : 0
        delegate: Rectangle {
            id: line
            property var it: pg.at(index, pg.rev)
            property bool pic: !pg.plain && (pg.look === "episodes" || (pg.h.of !== undefined && pg.h.of.t === "playlist"))
            property bool now: app.play !== null && it !== null && app.play.now.k === it.k
            width: list.width; height: pg.plain ? 72 : pg.look === "episodes" ? 116 : 78; color: tap.pressed ? "#303134" : "#00000000"
            Component.onCompleted: pg.need(index)
            Cover { id: pic; visible: line.pic; x: 18; anchors.verticalCenter: parent.verticalCenter; height: pg.look === "episodes" ? 98 : 62; width: pg.look === "episodes" ? 174 : 62
                path: !line.it || !line.pic ? "" : line.it.img || line.it.pimg || ""; icon: pg.look === "episodes" ? "tv" : "music_note"; part: line.it && line.it.o && line.it.d ? line.it.o / line.it.d : 0; seen: line.it !== null && app.seen(line.it) && pg.look === "episodes" }
            T { visible: !line.pic && !pg.plain; x: 18; width: 44; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; color: line.now ? app.accent : "#c4c7c5"; text: line.it ? String(line.it.i || index + 1) : "" }
            Column {
                x: pg.plain ? 24 : line.pic ? pic.x + pic.width + 18 : 78; width: parent.width - x - 110; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                T { width: parent.width; color: line.now ? app.accent : "#e3e3e3"; text: !line.it ? "" : (pg.look === "episodes" && line.it.t === "episode" && line.it.i && !(pg.h.of && pg.h.of.t === "playlist") ? line.it.i + ". " : "") + line.it.n }
                T { width: parent.width; kind: "small"; visible: text !== ""; text: !line.it || pg.plain ? "" : line.it.t === "episode" ? (pg.h.of && pg.h.of.t === "playlist" ? line.it.g || "" : "") : line.it.t === "track" ? line.it.who || (pg.h.of && pg.h.of.t === "playlist" ? line.it.g || "" : "") : app.under(line.it) }
            }
            T { visible: !pg.plain; anchors.right: parent.right; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter; kind: "small"; text: !line.it || !line.it.d ? "" : line.it.t === "track" ? app.clock(line.it.d) : app.length_(line.it.d) }
            Rectangle { anchors.bottom: parent.bottom; x: 18; width: parent.width - 36; height: 1; color: "#303134" }
            MouseArea { id: tap; objectName: "row:" + (line.it ? line.it.n : ""); anchors.fill: parent; enabled: line.it !== null; onClicked: app.open_(line.it, pg.plain ? "" : pg.path) }
        }
    }
    T { visible: pg.total === 0; anchors.horizontalCenter: parent.horizontalCenter; y: pg.topY + 60; width: parent.width - 100; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: pg.why !== "" ? pg.why : pg.loaded ? "There is nothing here." : "Loading..." }
    Btn { objectName: "reload"; visible: pg.why !== ""; anchors.horizontalCenter: parent.horizontalCenter; y: pg.topY + 150; label: "Try again"; onClicked: pg.fresh() }
}
