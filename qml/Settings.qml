import QtQuick 2.0

Item {
    id: pg
    property var s: app.st ? app.st.set : null
    property bool sure: false
    function put(k, v) { app.send("set?key=" + k + "&value=" + v) }
    Head { id: head; title: "Settings"; onBack: app.back() }
    Flickable {
        y: head.height; width: parent.width; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds
        contentWidth: width; contentHeight: col.height + 30; flickableDirection: Flickable.VerticalFlick
        Column {
            id: col
            x: 20; width: parent.width - 40; spacing: 12
            T { kind: "head"; text: "Account" }
            Row { spacing: 12
                Btn { objectName: "people"; visible: app.users.length > 1; icon: "person"; label: app.st && app.st.user !== "" ? app.st.user : "User"; onClicked: app.go({ page: "people" }) }
                T { visible: app.users.length <= 1; height: 68; verticalAlignment: Text.AlignVCenter; text: app.st ? app.st.user : "" }
                Btn { objectName: "logout"; icon: "logout"; label: pg.sure ? "Tap again to log out" : "Log out"; onClicked: { if (!pg.sure) { pg.sure = true; return } app.home(); app.send("signout") } }
            }
            T { kind: "head"; visible: app.servers.length > 0; text: "Server" }
            Repeater {
                model: app.servers
                Rectangle {
                    property bool me: app.st !== null && modelData.id === app.st.serverId
                    width: col.width; height: 72; radius: 18; color: tap.pressed ? "#5a5d5f" : me ? "#4a3a12" : "#1e1f20"
                    Ic { x: 18; anchors.verticalCenter: parent.verticalCenter; name: "dns"; size: 30 }
                    T { x: 64; width: parent.width - 330; anchors.verticalCenter: parent.verticalCenter; text: modelData.name }
                    T { anchors.right: parent.right; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter; kind: "small"; text: !me ? (modelData.owned ? "" : "shared with you") : app.st.phase !== "ready" ? "not connected" : ["over the internet", "in this network", "by relay, slow"][app.st.way] }
                    MouseArea { id: tap; objectName: "server:" + modelData.name; anchors.fill: parent; onClicked: app.send("server?id=" + encodeURIComponent(modelData.id)) }
                }
            }
            T { kind: "head"; text: "Quality of films" }
            Chips { width: parent.width; tag: "quality"; names: ["Automatic", "Little data", "Standard", "High"]; chosen: pg.s ? pg.s.quality : 0; onPicked: pg.put("quality", n) }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; text: ["Standard, and little data when the connection cannot keep up.", "360p, about 0.4 GB an hour.", "480p, about 0.8 GB an hour.", "480p, about 1.5 GB an hour."][pg.s ? pg.s.quality : 0] + " Counts from the next title on." }
            T { kind: "head"; text: "Subtitles" }
            Chips { width: parent.width; tag: "subs"; names: ["Small", "Normal", "Large", "Very large"]; chosen: !pg.s ? 1 : pg.s.subs < 100 ? 0 : pg.s.subs < 125 ? 1 : pg.s.subs < 175 ? 2 : 3; onPicked: pg.put("subs", [75, 100, 150, 200][n]) }
            T { kind: "head"; text: "Decoder for the picture" }
            Chips { width: parent.width; tag: "decoder"; names: ["Automatic", "The app's", "The car's"]; chosen: pg.s && pg.s.decoder ? pg.s.decoder : 0; onPicked: pg.put("decoder", n) }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; text: ["The app's own, and the car's if that one is too slow.", "Only the app's own.", "The car's. If it does not work, the app's own takes over."][pg.s && pg.s.decoder ? pg.s.decoder : 0] }
            T { kind: "head"; text: "Picture only while the car stands" }
            Chips { width: 300; tag: "stands"; names: ["No", "Yes"]; chosen: pg.s ? pg.s.stands : 0; onPicked: pg.put("stands", n) }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; text: pg.s && pg.s.stands ? "Sound only, from when the car reports that it drives until it stands again." : "Off: the picture also shows while driving. The driver must not watch then." }
            T { kind: "head"; text: "Next episode by itself" }
            Chips { width: 300; tag: "next"; names: ["No", "Yes"]; chosen: pg.s ? pg.s.next : 1; onPicked: pg.put("next", n) }
            T { kind: "head"; text: "Show what plays on the driver display" }
            Chips { width: 300; tag: "display"; names: ["No", "Yes"]; chosen: pg.s ? pg.s.display : 1; onPicked: pg.put("display", n) }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; lineHeight: 1.15
                text: "Plex " + (app.st ? app.st.version : "") + ": unofficial Plex client, not made or endorsed by Plex. Plex and its icon are trademarks of Plex, Inc.\nIt uses the car's internet connection. The login is kept in the car: log out here before you sell it.\nGPL 3.0. Icons: Google (Apache 2.0). Picture decoder: FFmpeg (LGPL 2.1), sound decoder after FFmpeg's, TLS: BearSSL (MIT)." }
        }
    }
}
