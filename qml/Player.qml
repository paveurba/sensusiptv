// what plays. The unit draws the picture of a film over everything here (view/screen.c), so nothing of the page lies on it
import QtQuick 2.0

Item {
    id: pg
    property var p: app.play || ({ state: "loading", why: "", ms: 0, dur: 0, at: 0, count: 0, repeat: 0, shuffle: 0, level: 0, pictures: 0, car: "unknown", view: true, w: 0, h: 0, lost: false, skip: null, now: { k: "", n: "", p: "", g: "", img: "", video: false, i: 0, pi: 0 } })
    property bool half: app.tile
    property bool video: p.now.video
    property bool stopped: p.state === "paused" || p.state === "failed"
    property bool choosing: false
    property int target: -1                       // where the finger is on the line, in ms
    property var place: half ? (video ? [12, 10, 430, 242] : [16, 10, 236, 236]) : (video ? [0, head.height, width, Math.round(width * 9 / 16)] : [(width - 400) / 2, head.height + 6, 400, 400])
    property bool picture: video && p.view && p.pictures === 0 && p.w > 0 && p.state !== "failed" && !(choosing && half)
    property string film: {                       // as text, so that it changes only when it is another place
        if (!picture) return "0,0,0,0"
        var w = place[2], h = Math.round(w * p.h / p.w)
        if (h > place[3]) { h = place[3]; w = Math.round(h * p.w / p.h) }
        return [Math.round(place[0] + (place[2] - w) / 2), Math.round(place[1] + (place[3] - h) / 2), w, h].join(",")
    }
    onFilmChanged: app.film = film.split(",").map(Number)
    Component.onCompleted: app.film = film.split(",").map(Number)
    Component.onDestruction: app.film = [0, 0, 0, 0]

    Head { id: head; visible: !pg.half; title: pg.video && pg.p.now.g !== "" ? pg.p.now.g : pg.video ? "" : pg.p.now.p; taken: 90; onBack: app.back()
        Btn { objectName: "stop"; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; kind: "icon"; icon: "close"; onClicked: app.send("act?what=stop") } }

    Rectangle {                                   // where the picture is, or why there is none
        x: pg.place[0]; y: pg.place[1]; width: pg.place[2]; height: pg.place[3]; color: pg.video ? "#000000" : "#1e1f20"
        Cover { visible: !pg.video; anchors.fill: parent; path: pg.video ? "" : pg.p.now.img; icon: "music_note" }
        Cover { visible: pg.video && !pg.picture; height: parent.height; width: Math.round(height / 1.5); anchors.left: parent.left; path: pg.video ? pg.p.now.img : ""; icon: "movie"; opacity: 0.55 }
        Column {
            visible: pg.video && !pg.picture; x: Math.round(parent.height / 1.5) + 20; width: parent.width - x - 20; anchors.verticalCenter: parent.verticalCenter; spacing: 14
            Ic { visible: !pg.p.view; name: "directions_car"; size: pg.half ? 40 : 56 }
            T { width: parent.width; wrapMode: Text.Wrap; font.pixelSize: pg.half ? 19 : 24
                text: pg.p.state === "failed" ? "" : pg.p.pictures === 2 ? "The picture of this film cannot be decoded here. The sound goes on." : pg.p.pictures === 3 ? "The last time, the app ended while the decoder was starting, so it is left alone. The sound goes on."
                    : !pg.p.view ? "The picture shows when the car stands still. The sound goes on." : "One moment..." }
            Btn { objectName: "dare"; visible: pg.p.pictures === 2 || pg.p.pictures === 3; height: 56; size_: 21; label: "Try anyway"; onClicked: app.send("act?what=dare") }
        }
    }
    // ---- beside it (half) or below it (full)
    Item {
        id: words
        x: pg.half ? pg.place[0] + pg.place[2] + 16 : 28; y: pg.half ? 10 : pg.place[1] + pg.place[3] + 16; width: parent.width - x - (pg.half ? 12 : 28); height: pg.half ? 242 : 84
        Row { visible: pg.half; anchors.right: parent.right; spacing: 0
            Btn { objectName: "back"; kind: "icon"; width: 58; height: 58; icon: "arrow_back"; onClicked: app.back() }
            Btn { objectName: "options2"; visible: pg.video; kind: "icon"; width: 58; height: 58; icon: "subtitles"; onClicked: pg.choosing = true }
            Btn { objectName: "queue2"; visible: !pg.video; kind: "icon"; width: 58; height: 58; icon: "queue_music"; onClicked: app.go({ page: "queue" }) }
            Btn { objectName: "full"; kind: "icon"; width: 58; height: 58; icon: "fullscreen"; onClicked: app.fullScreenAsked() }
            Btn { objectName: "stop2"; kind: "icon"; width: 58; height: 58; icon: "close"; onClicked: app.send("act?what=stop") } }
        Column {
            y: pg.half ? 66 : 0; width: parent.width; spacing: 4
            T { width: parent.width; kind: "title"; font.pixelSize: pg.half ? 24 : 30; horizontalAlignment: pg.half ? Text.AlignLeft : Text.AlignHCenter; wrapMode: pg.half ? Text.Wrap : Text.NoWrap; maximumLineCount: pg.half ? 3 : 1; text: pg.p.now.n }
            T { width: parent.width; kind: "small"; font.pixelSize: pg.half ? 20 : 23; horizontalAlignment: pg.half ? Text.AlignLeft : Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2
                color: pg.p.state === "failed" ? "#ffb4ab" : "#c4c7c5"
                text: pg.p.state === "failed" ? pg.p.why : pg.p.note ? pg.p.note : pg.p.lost && pg.stopped ? "Paused: another source has the sound" : pg.video ? (pg.p.now.pi ? "Season " + pg.p.now.pi + ", episode " + pg.p.now.i : "") : pg.p.now.g }
        }
    }
    // ---- the line
    Item {
        id: line
        x: 28; width: parent.width - 56; y: pg.half ? 262 : words.y + words.height; height: 60
        property real part: pg.p.dur > 0 ? Math.max(0, Math.min(1, (pg.target >= 0 ? pg.target : app.ms) / pg.p.dur)) : 0
        Rectangle { y: 14; width: parent.width; height: 8; radius: 4; color: "#444746" }
        Rectangle { y: 14; width: parent.width * line.part; height: 8; radius: 4; color: app.accent }
        Rectangle { y: 18 - width / 2; x: parent.width * line.part - width / 2; width: slide.pressed ? 34 : 24; height: width; radius: width / 2; color: app.accent }
        T { y: 32; kind: "small"; text: app.clock(pg.target >= 0 ? pg.target : app.ms) }
        T { y: 32; anchors.right: parent.right; kind: "small"; text: pg.p.dur > 0 ? app.clock(pg.p.dur) : "" }
        T { y: 32; anchors.horizontalCenter: parent.horizontalCenter; kind: "small"; visible: pg.p.state === "loading"; text: "Loading..." }
        MouseArea {
            id: slide; objectName: "line"; anchors.fill: parent; anchors.topMargin: -8; anchors.leftMargin: -12; anchors.rightMargin: -12; preventStealing: true
            function to(x) { return Math.round(Math.max(0, Math.min(1, (x - 12) / line.width)) * pg.p.dur) }
            onPressed: pg.target = to(mouse.x)
            onPositionChanged: if (pressed) pg.target = to(mouse.x)
            onCanceled: pg.target = -1
            onReleased: { var t = to(mouse.x); app.send("seek?ms=" + t, function () { if (pg) pg.target = -1 }) }
        }
    }
    function by(ms) { app.send("seek?ms=" + Math.max(0, Math.round(app.ms + ms))) }
    // ---- the buttons
    Row {
        id: keys
        property int one: pg.half ? 72 : 92
        anchors.horizontalCenter: parent.horizontalCenter; y: pg.half ? parent.height - height - 2 : line.y + line.height + 10; height: one; spacing: pg.half ? 18 : 22
        Btn { objectName: "prev"; kind: "icon"; width: keys.one; height: width; iconSize: 48; icon: "skip_previous"; onClicked: app.send("act?what=prev") }
        Btn { objectName: "minus"; visible: pg.video; kind: "icon"; width: keys.one; height: width; iconSize: 46; icon: "replay_10"; onClicked: pg.by(-10000) }
        Rectangle { width: keys.one; height: width; radius: width / 2; color: toggle.pressed ? "#c9921a" : app.accent
            Image { anchors.centerIn: parent; width: 54; height: 54; source: "icons/" + (pg.stopped ? "play_arrow" : "pause") + "_dark.png" }
            MouseArea { id: toggle; objectName: "toggle"; anchors.fill: parent; onClicked: app.send("act?what=toggle") } }
        Btn { objectName: "plus"; visible: pg.video; kind: "icon"; width: keys.one; height: width; iconSize: 46; icon: "forward_30"; onClicked: pg.by(30000) }
        Btn { objectName: "next"; kind: "icon"; width: keys.one; height: width; iconSize: 48; icon: "skip_next"; on: pg.p.at + 1 < pg.p.count || pg.p.repeat === 1; onClicked: app.send("act?what=next") }
    }
    Btn { objectName: "skip"; visible: pg.p.skip !== null && pg.video; anchors.right: parent.right; anchors.rightMargin: 14; y: pg.half ? words.y + 184 : keys.y + 12; height: 58; size_: 21; kind: "fill"; label: pg.p.skip && pg.p.skip.what === "credits" ? "Skip credits" : "Skip intro"; onClicked: app.send("seek?ms=" + pg.p.skip.to) }
    Row {
        visible: !pg.half; anchors.horizontalCenter: parent.horizontalCenter; y: keys.y + keys.height + 14; spacing: 12
        Btn { objectName: "options"; visible: pg.video; icon: "subtitles"; label: "Sound and subtitles"; size_: 21; onClicked: pg.choosing = true }
        Btn { objectName: "queue"; icon: "queue_music"; label: "Queue"; size_: 21; visible: pg.p.count > 1; onClicked: app.go({ page: "queue" }) }
        Btn { objectName: "repeat"; visible: !pg.video; kind: "icon"; lit: pg.p.repeat > 0; icon: pg.p.repeat === 2 ? "repeat_one" : "repeat"; onClicked: app.send("repeat?how=" + (pg.p.repeat + 1) % 3) }
    }
    // ---- sound and subtitles: over the lower part, or in the half screen over all of it, where the picture gives way
    Rectangle {
        visible: pg.choosing; y: pg.half ? 0 : pg.place[1] + pg.place[3]; width: parent.width; height: parent.height - y; color: "#131314"
        MouseArea { anchors.fill: parent }
        T { x: 24; y: 18; kind: "head"; text: "Sound and subtitles" }
        Btn { objectName: "options:close"; anchors.right: parent.right; anchors.rightMargin: 10; y: 2; kind: "icon"; icon: "close"; onClicked: pg.choosing = false }
        Flickable {
            y: 72; width: parent.width; height: parent.height - y; clip: true; contentWidth: width; contentHeight: both.height + 20; flickableDirection: Flickable.VerticalFlick; boundsBehavior: Flickable.StopAtBounds
            Row {
                id: both; x: 16; width: parent.width - 32; spacing: 12
                Repeater {
                    model: [2, 3]
                    Column {
                        id: col
                        property int kind_: modelData
                        property var all: { var o = kind_ === 3 ? [{ id: 0, name: "No subtitles", on: 1 }] : []; for (var i = 0; i < app.streams.length; i++) if (app.streams[i].kind === kind_) { o.push(app.streams[i]); if (app.streams[i].on && kind_ === 3) o[0] = { id: 0, name: "No subtitles", on: 0 } } return o }
                        width: (both.width - 12) / 2; spacing: 8
                        Repeater {
                            model: col.all
                            Rectangle {
                                width: col.width; height: 62; radius: 14; color: modelData.on ? "#4a3a12" : hit.pressed ? "#5a5d5f" : "#1e1f20"
                                Ic { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 26; name: "check"; visible: !!modelData.on }
                                T { x: 48; width: parent.width - 58; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 21; text: modelData.name || "Unnamed" }
                                MouseArea { id: hit; objectName: "stream:" + modelData.name; anchors.fill: parent; onClicked: { pg.choosing = false; app.send("stream?" + (col.kind_ === 2 ? "audio=" : "subtitle=") + modelData.id) } }
                            }
                        }
                    }
                }
            }
        }
    }
}
