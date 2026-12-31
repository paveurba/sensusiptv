// a title in a row or a grid: its picture and two lines
import QtQuick 2.0

Item {
    id: k
    property var it: null
    property int wide: 160
    property int tall: 240
    property bool lines: true
    signal chosen()
    width: wide; height: tall + (lines ? 58 : 30)
    Cover {
        id: pic
        width: k.wide; height: k.tall
        path: !k.it ? "" : k.it.t === "episode" && k.tall > k.wide ? (k.it.gimg || k.it.img || "") : (k.it.img || k.it.pimg || k.it.gimg || "")
        icon: !k.it ? "" : k.it.t === "artist" || k.it.t === "album" || k.it.t === "track" ? "music_note" : k.it.t === "playlist" ? "playlist_play" : k.it.t === "show" || k.it.t === "season" || k.it.t === "episode" ? "tv" : "movie"
        part: k.it && k.it.o && k.it.d ? k.it.o / k.it.d : 0
        seen: k.it !== null && k.it !== undefined && app.seen(k.it)
        Rectangle { anchors.fill: parent; color: "#40ffffff"; visible: tap.pressed }
    }
    T { y: k.tall + 6; width: k.wide; font.pixelSize: 20; text: k.it ? app.name_(k.it) : "" }
    T { y: k.tall + 31; width: k.wide; visible: k.lines; kind: "small"; font.pixelSize: 18; text: k.it ? app.under(k.it) : "" }
    MouseArea { id: tap; objectName: "card:" + (k.it ? k.it.n : ""); anchors.fill: parent; enabled: !!k.it; onClicked: k.chosen() }
}
