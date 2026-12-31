// the groups of the playlist, the favourites first
import QtQuick 2.0

Item {
    id: pg
    property bool half: app.tile
    property var all: {
        var o = [{ g: "", t: "All channels", n: app.st ? app.st.channels : 0 }]
        if (app.favourites > 0) o.unshift({ g: "*", t: "Favourites", n: app.favourites })
        var x = app.groups || []
        for (var i = 0; i < x.length; i++) o.push({ g: x[i].g, t: x[i].g, n: x[i].n })
        return o
    }
    Item {
        id: top; width: parent.width; height: pg.half ? 72 : 92
        T { x: 22; kind: "title"; anchors.verticalCenter: parent.verticalCenter; text: pg.half ? "" : "UpaTV" }
        T { visible: app.st !== null && app.st.why !== ""; x: pg.half ? 22 : 150; width: icons.x - x - 10; kind: "small"; font.pixelSize: 17; color: "#ffb4ab"; wrapMode: Text.Wrap; maximumLineCount: 3; anchors.verticalCenter: parent.verticalCenter; text: app.st ? app.st.why : "" }
        Row {
            id: icons; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
            Btn { objectName: "full"; visible: pg.half; kind: "icon"; icon: "fullscreen"; onClicked: app.fullScreenAsked() }
            Btn { objectName: "search"; kind: "icon"; icon: "search"; onClicked: app.go({ page: "search" }) }
            Btn { objectName: "settings"; kind: "icon"; icon: "settings"; onClicked: app.go({ page: "settings" }) }
        }
    }
    GridView {
        id: grid
        x: 12; y: top.height; width: parent.width - 24; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.floor(width / 2); cellHeight: pg.half ? 92 : 112
        model: pg.all
        delegate: Item {
            width: grid.cellWidth; height: grid.cellHeight
            Rectangle {
                anchors.fill: parent; anchors.margins: 6; radius: 16; color: tap.pressed ? "#5a5d5f" : modelData.g === "*" ? app.lit : "#1e1f20"
                T { x: 22; width: parent.width - 44; y: parent.height / 2 - height + 2; font.bold: true; text: modelData.t }
                T { x: 22; y: parent.height / 2 + 6; kind: "small"; text: modelData.n + (modelData.n === 1 ? " channel" : " channels") }
                MouseArea { id: tap; objectName: "group:" + modelData.t; anchors.fill: parent; onClicked: app.go({ page: "list", title: modelData.t, g: modelData.g }) }
            }
        }
    }
}
