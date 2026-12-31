// channels one below the other, fetched sixty at a time as they come into view
import QtQuick 2.0

ListView {
    id: list
    property string g: ""
    property string q: ""
    property bool numbers: true
    property bool ready: true                     // false: nothing is asked for yet
    property int total: 0
    property bool loaded: false
    property var got: ({})
    property var asked: ({})
    property int rev: 0
    property int run: 0
    property bool gone: false
    clip: true; boundsBehavior: Flickable.StopAtBounds; cacheBuffer: 300
    Component.onDestruction: gone = true
    Component.onCompleted: fresh()
    onGChanged: fresh()
    onQChanged: fresh()
    onReadyChanged: fresh()
    function fresh() { run++; got = {}; asked = {}; total = 0; loaded = false; rev++; if (ready) need(0) }
    function need(i) {
        var n = Math.floor(i / 60), mine = run
        if (asked[n]) return
        asked[n] = 1
        app.request("GET", "list?g=" + encodeURIComponent(g) + "&q=" + encodeURIComponent(q) + "&start=" + n * 60 + "&size=60", function (r) {
            if (!list || list.gone || mine !== list.run) return
            if (!r || !r.ok) { delete list.asked[n]; return }
            for (var k = 0; k < r.items.length; k++) list.got[n * 60 + k] = r.items[k]
            list.total = r.total; list.loaded = true; list.rev++
        })
    }
    function at(i, r) { return got[i] || null }
    model: total
    delegate: Rectangle {
        id: line
        property var it: list.at(index, list.rev)
        property bool fav: list.rev >= 0 && it !== null && it.f === 1      // rev: the object stays the same when its f changes
        property bool now: app.play !== null && it !== null && app.play.n === it.n && app.play.g === it.g
        width: list.width; height: 82; color: tap.pressed ? "#303134" : now ? app.lit : "#00000000"
        Component.onCompleted: list.need(index)
        T { x: 14; width: 64; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; kind: "small"; text: String(index + 1) }
        T { x: 92; width: parent.width - 200; y: list.g === "" || list.g === "*" ? 12 : 26; font.pixelSize: 26; color: line.now ? app.accent : "#e3e3e3"; text: line.it ? line.it.n : "" }
        T { visible: list.g === "" || list.g === "*"; x: 92; y: 46; width: parent.width - 200; kind: "small"; font.pixelSize: 18; text: line.it ? line.it.g : "" }
        Rectangle { anchors.bottom: parent.bottom; x: 18; width: parent.width - 36; height: 1; color: "#303134" }
        MouseArea { id: tap; objectName: "row:" + (line.it ? line.it.n : ""); anchors.fill: parent; enabled: line.it !== null; onClicked: app.start(line.it, list.g, list.q) }
        Btn { objectName: "fav:" + (line.it ? line.it.n : ""); anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; kind: "icon"; icon: line.fav ? "star" : "star_border"
            onClicked: { var it = line.it, to = line.fav ? 0 : 1; if (it) app.send("favourite?k=" + it.k + "&s=" + app.serial + "&on=" + to, function (r) { if (r && r.ok && list && !list.gone) { it.f = to; list.rev++ } }) } }
    }
    T { parent: list; visible: list.ready && list.loaded && list.total === 0; anchors.horizontalCenter: parent.horizontalCenter; y: 60; text: "Nothing found." }
}
