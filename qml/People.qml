// the people of the Plex Home, and the PIN of one who has one
import QtQuick 2.0

Item {
    id: pg
    property var who: null                        // whose PIN is asked for
    property string pin: ""
    property bool half: app.tile
    property bool sent: false
    property string err: app.st ? app.st.pinError : ""
    onErrChanged: if (sent && err !== "...") { sent = false; if (err !== "") pin = "" }
    function send_(id, pin) { sent = true; app.send("user?id=" + encodeURIComponent(id) + "&pin=" + pin) }
    function key(k) { if (sent) return; if (k === "DEL") pin = pin.slice(0, -1); else if (pin.length < 4) pin += k; if (pin.length === 4) send_(who.id, pin) }
    Head { id: head; title: pg.who ? "PIN of " + pg.who.name : "Who is watching?"; onBack: { if (pg.who) { pg.who = null; pg.pin = "" } else app.back() } }
    Flickable {
        visible: !pg.who; y: head.height; width: parent.width; height: parent.height - y; clip: true; contentWidth: width; contentHeight: flow.height + 20; flickableDirection: Flickable.VerticalFlick; boundsBehavior: Flickable.StopAtBounds
        Flow {
            id: flow; x: 20; width: parent.width - 40; spacing: 14
            Repeater {
                model: app.users
                Rectangle {
                    property bool me: app.st !== null && modelData.id === app.st.userId
                    width: (flow.width - 14) / 2; height: 96; radius: 20; color: tap.pressed ? "#5a5d5f" : me ? "#4a3a12" : "#1e1f20"
                    Rectangle { x: 16; anchors.verticalCenter: parent.verticalCenter; width: 60; height: 60; radius: 30; color: "#444746"; Ic { anchors.centerIn: parent; name: "person"; size: 38 } }
                    T { x: 92; width: parent.width - 140; anchors.verticalCenter: parent.verticalCenter; text: modelData.name }
                    Ic { visible: !!modelData.locked; anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter; size: 26; opacity: 0.6; name: "lock" }
                    MouseArea { id: tap; objectName: "user:" + modelData.name; anchors.fill: parent; onClicked: { if (parent.me) app.home(); else if (modelData.locked) { pg.pin = ""; pg.who = modelData } else pg.send_(modelData.id, "") } }
                }
            }
        }
    }
    Item {
        visible: pg.who !== null; y: head.height; width: parent.width; height: parent.height - y
        Column {
            x: pg.half ? 40 : (parent.width - width) / 2; y: pg.half ? 60 : 30; width: 260; spacing: 20
            Row { spacing: 20; anchors.horizontalCenter: parent.horizontalCenter; Repeater { model: 4; Rectangle { width: 34; height: 34; radius: 17; color: index < pg.pin.length ? app.accent : "#444746" } } }
            T { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; font.pixelSize: 21; color: pg.sent ? "#c4c7c5" : "#ffb4ab"; text: pg.sent ? "One moment..." : pg.err !== "..." ? pg.err : "" }
        }
        Grid {
            columns: 3; spacing: 10; x: pg.half ? 370 : (parent.width - width) / 2; y: pg.half ? 4 : 180
            Repeater {
                model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0", "DEL"]
                Rectangle {
                    width: 104; height: pg.half ? 68 : 92; radius: 20; opacity: modelData === "" ? 0 : 1; color: hit.pressed ? "#5a5d5f" : "#303134"
                    Ic { visible: modelData === "DEL"; anchors.centerIn: parent; name: "backspace" }
                    Text { visible: modelData !== "DEL"; anchors.centerIn: parent; color: "#e3e3e3"; font.pixelSize: 34; text: modelData }
                    MouseArea { id: hit; objectName: "pin:" + modelData; anchors.fill: parent; enabled: modelData !== ""; onClicked: pg.key(modelData) }
                }
            }
        }
    }
}
