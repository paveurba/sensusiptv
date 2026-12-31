// the libraries, and the rows the server puts on its home page
import QtQuick 2.0

Item {
    id: pg
    property bool half: app.tile
    Item {
        id: top; width: parent.width; height: pg.half ? 72 : 92
        ListView {
            id: libs; x: 16; width: icons.x - 24; height: 60; anchors.verticalCenter: parent.verticalCenter; orientation: ListView.Horizontal; spacing: 10; clip: true; boundsBehavior: Flickable.StopAtBounds
            model: app.libs
            delegate: Rectangle {
                width: row.width + 40; height: 60; radius: 30; color: tap.pressed ? "#5a5d5f" : "#303134"
                Row { id: row; anchors.centerIn: parent; spacing: 8
                    Ic { size: 28; anchors.verticalCenter: parent.verticalCenter; name: modelData.type === "movie" ? "movie" : modelData.type === "show" ? "tv" : "music_note" }
                    T { font.pixelSize: 23; font.bold: true; text: modelData.name } }
                MouseArea { id: tap; objectName: "lib:" + modelData.name; anchors.fill: parent; onClicked: app.openLib(modelData) }
            }
        }
        Row {
            id: icons; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
            Btn { objectName: "full"; visible: pg.half; kind: "icon"; icon: "fullscreen"; onClicked: app.fullScreenAsked() }
            Btn { objectName: "playlists"; kind: "icon"; icon: "playlist_play"; onClicked: app.go({ page: "list", title: "Playlists", path: "/playlists?playlistType=audio,video", look: "square" }) }
            Btn { objectName: "search"; kind: "icon"; icon: "search"; onClicked: app.go({ page: "search" }) }
            Btn { objectName: "settings"; kind: "icon"; icon: "settings"; onClicked: app.go({ page: "settings" }) }
        }
    }
    ListView {
        id: rows
        y: top.height; width: parent.width; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds; spacing: 10; cacheBuffer: 200
        model: app.hubs || []
        delegate: Item {
            id: hub
            property var h: modelData
            property bool square: h.type === "artist" || h.type === "album" || h.type === "track" || h.type === "playlist"
            property int tall: pg.half ? 168 : square ? 180 : 222
            property int wide: square ? tall : Math.round(tall * 2 / 3)
            width: rows.width; height: 40 + tall + 62
            T { x: 18; kind: "head"; font.pixelSize: 24; width: parent.width - 180; text: hub.h.name }
            T { visible: hub.h.path !== ""; anchors.right: parent.right; anchors.rightMargin: 18; font.pixelSize: 21; color: app.accent; text: "Show all"
                MouseArea { objectName: "all:" + hub.h.name; anchors.fill: parent; anchors.margins: -14; onClicked: app.go({ page: "list", title: hub.h.name, path: hub.h.path, look: hub.square ? "square" : "poster" }) } }
            ListView {
                y: 38; width: parent.width; height: hub.tall + 60; orientation: ListView.Horizontal; spacing: 14; boundsBehavior: Flickable.StopAtBounds; cacheBuffer: 160
                model: hub.h.items
                header: Item { width: 18; height: 1 }
                footer: Item { width: 18; height: 1 }
                delegate: Card { it: modelData; wide: hub.wide; tall: hub.tall; onChosen: app.open_(modelData, "") }
            }
        }
    }
    Column {
        visible: rows.count === 0; anchors.centerIn: rows; width: parent.width - 100; spacing: 20
        T { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: app.hubsWhy !== "" ? app.hubsWhy : app.hubs === null ? "Loading..." : "Your server has nothing on its home page yet." }
        Btn { objectName: "reload"; visible: app.hubsWhy !== ""; anchors.horizontalCenter: parent.horizontalCenter; label: "Try again"; onClicked: app.loadHome() }
    }
}
