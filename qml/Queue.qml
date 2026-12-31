// what comes next
import QtQuick 2.0

Item {
    id: pg
    property var items: []
    property int from: 0
    property int count: 0
    property int now: app.play ? app.play.at : -1
    property bool gone: false
    Component.onDestruction: gone = true
    Component.onCompleted: load()
    onNowChanged: if (count > 0 && (now < from || now >= from + items.length)) load()
    function load() { app.request("GET", "queue", function (r) { if (!pg || pg.gone || !r || !r.ok) return; pg.from = r.from; pg.count = r.count; pg.items = r.items; list.positionViewAtIndex(Math.max(0, r.at - r.from), ListView.Beginning) }) }
    Head { id: head; title: "Queue" + (pg.count ? "  (" + pg.count + ")" : ""); onBack: app.back() }
    ListView {
        id: list
        y: head.height; width: parent.width; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds
        model: pg.items
        delegate: Rectangle {
            property bool now: pg.from + index === pg.now
            width: list.width; height: 78; color: tap.pressed ? "#303134" : now ? "#2a2413" : "#00000000"
            T { x: 18; width: 54; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; kind: "small"; text: String(pg.from + index + 1) }
            Column { x: 88; width: parent.width - 200; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                T { width: parent.width; color: now ? app.accent : "#e3e3e3"; text: modelData.n }
                T { width: parent.width; kind: "small"; text: modelData.g || modelData.p } }
            T { anchors.right: parent.right; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter; kind: "small"; text: modelData.d ? app.clock(modelData.d) : "" }
            MouseArea { id: tap; objectName: "queue:" + modelData.n; anchors.fill: parent; onClicked: app.send("jump?n=" + (pg.from + index)) }
        }
    }
}
