// logging in with the phone: a picture to scan or a code to type at plex.tv/link, and nothing to type here
import QtQuick 2.0

Item {
    id: pg
    property bool half: app.tile
    property var s: app.st ? app.st.signin : null
    property string mode: s ? s.state : ""
    property int dot: half ? 7 : 10
    property string code: s ? s.qr : ""
    property var runs: []                          // the dark parts, as [x, y, length]
    onCodeChanged: {
        var out = [], n = s ? s.size : 0
        for (var y = 0; y < n; y++) for (var x = 0; x < n; x++) if (code.charAt(y * n + x) === "1") { var a = x; while (x + 1 < n && code.charAt(y * n + x + 1) === "1") x++; out.push([a, y, x - a + 1]) }
        runs = out
    }
    property bool welcome: true
    function begin() { welcome = false; app.send("signin") }
    Component.onDestruction: if (!welcome) app.request("POST", "signin/stop", null)

    Column {
        visible: pg.welcome; anchors.centerIn: parent; width: parent.width - 100; spacing: pg.half ? 16 : 28
        T { width: parent.width; kind: "title"; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: "Your films, series and music" }
        T { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: "#c4c7c5"; text: "Unofficial Plex client, not made or endorsed by Plex. It plays from your own Plex server. You log in with your phone; no password is typed in the car." }
        T { visible: app.st !== null && app.st.why !== ""; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: "#ffb4ab"; text: app.st ? app.st.why : "" }
        Btn { objectName: "login"; anchors.horizontalCenter: parent.horizontalCenter; kind: "fill"; label: "Log in to Plex"; onClicked: pg.begin() }
    }
    Item {
        visible: !pg.welcome; anchors.fill: parent
        Rectangle {
            id: pic
            objectName: "qr"
            x: pg.half ? 24 : (parent.width - width) / 2; y: pg.half ? 24 : 40; width: ((pg.s && pg.s.size ? pg.s.size : 29) + 8) * pg.dot; height: width; color: "#ffffff"; radius: 8
            Repeater { model: pg.runs; Rectangle { x: (modelData[0] + 4) * pg.dot; y: (modelData[1] + 4) * pg.dot; width: modelData[2] * pg.dot; height: pg.dot; color: "#000000" } }
            Rectangle { anchors.fill: parent; radius: 8; color: "#f01e1f20"; visible: pg.mode !== "wait"
                T { anchors.centerIn: parent; width: parent.width - 30; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: pg.mode === "failed" ? pg.s.why : pg.mode === "check" ? "Logged in. Looking for your server..." : "One moment..." } }
        }
        Column {
            x: pg.half ? pic.x + pic.width + 26 : 40; y: pg.half ? pic.y : pic.y + pic.height + 24; width: parent.width - x - (pg.half ? 16 : 40); spacing: pg.half ? 10 : 14
            T { width: parent.width; font.pixelSize: pg.half ? 22 : 25; wrapMode: Text.Wrap; text: "Scan the picture with your phone's camera and confirm there. Or open plex.tv/link and type:" }
            Text { width: parent.width; horizontalAlignment: pg.half ? Text.AlignLeft : Text.AlignHCenter; color: app.accent; font.pixelSize: pg.half ? 52 : 68; font.bold: true; font.letterSpacing: 10; textFormat: Text.PlainText; text: pg.mode === "wait" ? pg.s.code : "----" }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; color: pg.mode === "wait" && pg.s.why !== "" ? "#ffb4ab" : "#c4c7c5"; text: pg.mode === "wait" && pg.s.why !== "" ? pg.s.why : "Only log in to your own car: whoever confirms this code lets it use their account." }
            Btn { objectName: "newqr"; visible: pg.mode === "failed"; kind: "fill"; label: "Try again"; onClicked: pg.begin() }
        }
    }
}
