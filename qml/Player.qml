// the channel that plays. The unit draws its picture over everything here (view/screen.c), so nothing of the page lies on it.
// In full screen all but the picture goes away after some seconds; a touch anywhere brings it back
import QtQuick 2.0

Item {
    id: pg
    property var p: app.play || ({ state: "loading", why: "", note: "", ms: 0, live: true, at: 0, count: 0, pictures: 0, car: "unknown", view: true, drive: 0, w: 0, h: 0, lost: false, n: "", g: "", sound: 0 })
    property bool half: app.tile
    property bool stopped: p.state === "paused" || p.state === "failed"
    property bool picture: p.view && p.pictures === 0 && p.w > 0 && p.state !== "failed"
    property int zoom: app.st ? app.st.set.zoom : 1       // 0 all of it, 1 larger, 2 as high as the screen: the sides are cut off
    property bool alone: false                    // only the picture
    property bool only: alone && !half && picture && !stopped
    property int high: zoom === 0 ? Math.round(width * 9 / 16) : Math.round(width * 3 / 4)     // of its place while the rest is there
    property var place: half ? [12, 10, 430, 242] : only ? [0, 0, width, height] : [0, head.height, width, high]
    property string film: {                       // as text, so that it changes only when it is another place
        if (!picture) return "0,0,0,0"
        var w = place[2], h = Math.round(w * p.h / p.w)
        if (h > place[3]) { h = place[3]; w = Math.round(h * p.w / p.h) }
        var to = zoom === 0 || half ? 0 : zoom === 2 ? place[3] : Math.min(place[3], Math.round(width * 3 / 4))
        if (h < to) { h = to; w = Math.round(h * p.w / p.h) }      // wider than the screen: the unit cuts it off at its edges
        return [Math.round(place[0] + (place[2] - w) / 2), Math.round(place[1] + (place[3] - h) / 2), w, h].join(",")
    }
    onFilmChanged: app.film = film.split(",").map(Number)
    Component.onCompleted: { app.film = film.split(",").map(Number); wake() }
    Component.onDestruction: app.film = [0, 0, 0, 0]

    function wake() { alone = false; rest.restart() }
    function act(what) { wake(); app.send("act?what=" + what) }
    onPictureChanged: wake()
    onStoppedChanged: wake()
    onHalfChanged: wake()
    Timer { id: rest; interval: 6000; onTriggered: if (pg.picture && !pg.stopped && !pg.half) pg.alone = true }

    Rectangle { visible: pg.only; anchors.fill: parent; color: "#000000" }
    Item {
        id: rest_; anchors.fill: parent; visible: !pg.only
        Head { id: head; visible: !pg.half; title: pg.p.n; taken: 90; onBack: app.back()
            Btn { objectName: "stop"; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; kind: "icon"; icon: "close"; onClicked: app.send("act?what=stop") } }

        Rectangle {                               // where the picture is, or why there is none
            x: pg.half ? 12 : 0; y: pg.half ? 10 : head.height; width: pg.half ? 430 : pg.width; height: pg.half ? 242 : pg.high; color: "#000000"
            MouseArea { objectName: "picture"; anchors.fill: parent; enabled: pg.picture && !pg.half && !pg.stopped; onClicked: pg.alone = true }
            Column {
                visible: !pg.picture; width: parent.width - 60; anchors.centerIn: parent; spacing: 14
                Ic { anchors.horizontalCenter: parent.horizontalCenter; visible: !(pg.half && !pg.p.view); name: pg.p.view ? "tv" : "directions_car"; size: pg.half ? 40 : 72; opacity: 0.6 }
                T { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; font.pixelSize: pg.half ? 19 : 25; color: pg.p.state === "failed" ? "#ffb4ab" : "#e3e3e3"
                    text: pg.p.state === "failed" ? pg.p.why : pg.p.pictures === 2 ? "The picture cannot be decoded here. The sound goes on." : pg.p.pictures === 3 ? "The last time, the app ended while the decoder was starting, so it is left alone. The sound goes on."
                        : !pg.p.view ? "The car is moving. The sound goes on; the picture is for passengers only." : pg.p.note !== "" ? pg.p.note : "One moment..." }
                Btn { objectName: "passenger"; anchors.horizontalCenter: parent.horizontalCenter; visible: !pg.p.view && pg.p.state !== "failed"; height: pg.half ? 48 : 56; size_: pg.half ? 19 : 21; label: "I'm not the driver"; onClicked: { pg.wake(); app.send("passenger?drive=" + pg.p.drive) } }
                Btn { objectName: "dare"; anchors.horizontalCenter: parent.horizontalCenter; visible: pg.p.pictures === 2 || pg.p.pictures === 3; height: 56; size_: 21; label: "Try anyway"; onClicked: pg.act("dare") }
            }
        }
        // ---- beside it (half) or below it (full)
        Item {
            x: pg.half ? 458 : 28; y: pg.half ? 10 : head.height + pg.high + (pg.zoom === 0 ? 24 : 8); width: parent.width - x - (pg.half ? 12 : 28); height: pg.half ? 242 : 28
            Row { visible: pg.half; anchors.right: parent.right
                Btn { objectName: "back"; kind: "icon"; width: 58; height: 58; icon: "arrow_back"; onClicked: app.back() }
                Btn { objectName: "full"; kind: "icon"; width: 58; height: 58; icon: "fullscreen"; onClicked: app.fullScreenAsked() }
                Btn { objectName: "stop2"; kind: "icon"; width: 58; height: 58; icon: "close"; onClicked: app.send("act?what=stop") } }
            Column {
                y: pg.half ? 66 : 0; width: parent.width; spacing: 6
                T { visible: pg.half; width: parent.width; kind: "title"; font.pixelSize: 26; wrapMode: Text.Wrap; maximumLineCount: 2; text: pg.p.n }
                T { width: parent.width; kind: "small"; font.pixelSize: 21; horizontalAlignment: pg.half ? Text.AlignLeft : Text.AlignHCenter; wrapMode: pg.half ? Text.Wrap : Text.NoWrap; maximumLineCount: pg.half ? 3 : 1
                    text: pg.p.state === "failed" ? "" : pg.p.note !== "" ? pg.p.note : pg.p.lost && pg.stopped ? "Paused: another source has the sound" : pg.p.state === "paused" ? "Paused" : pg.p.state === "loading" ? "Loading..." : (pg.p.live ? "Live" : "Recording") + (pg.p.h ? "   " + pg.p.h + "p" : "") }
            }
        }
        Row {
            id: keys
            property int one: pg.half ? 84 : 88
            anchors.horizontalCenter: parent.horizontalCenter; y: pg.half ? parent.height - height - 14 : head.height + pg.high + (pg.zoom === 0 ? 76 : 42); height: one; spacing: pg.half ? 30 : 36
            Btn { objectName: "prev"; kind: "icon"; width: keys.one; height: width; iconSize: 54; icon: "skip_previous"; on: pg.p.count > 1; onClicked: pg.act("prev") }
            Rectangle { width: keys.one; height: width; radius: width / 2; color: toggle.pressed ? "#3a9ccc" : app.accent
                Image { anchors.centerIn: parent; width: 58; height: 58; source: "icons/" + (pg.stopped ? "play_arrow" : "pause") + "_dark.png" }
                MouseArea { id: toggle; objectName: "toggle"; anchors.fill: parent; onClicked: pg.act("toggle") } }
            Btn { objectName: "next"; kind: "icon"; width: keys.one; height: width; iconSize: 54; icon: "skip_next"; on: pg.p.count > 1; onClicked: pg.act("next") }
        }
        Btn { objectName: "zoom"; visible: !pg.half; anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: keys.verticalCenter; size_: 21; icon: "fullscreen"; label: ["Whole", "Larger", "Fill"][pg.zoom]
            onClicked: { pg.wake(); app.send("set?key=zoom&value=" + (pg.zoom + 1) % 3) } }
        Row {                                     // the languages, if there are several
            visible: !pg.half && app.sounds.length > 1; anchors.horizontalCenter: parent.horizontalCenter; y: keys.y + keys.height + (pg.zoom === 0 ? 24 : 10); spacing: 10
            Repeater {
                model: visible ? app.sounds : []
                Btn { objectName: "sound:" + index; height: 58; size_: 21; lit: index === pg.p.sound; label: modelData !== "" ? modelData : "Sound " + (index + 1); onClicked: { pg.wake(); app.send("sound?n=" + index) } }
            }
        }
    }
    MouseArea { objectName: "wake"; visible: pg.only; anchors.fill: parent; onClicked: pg.wake() }
}
