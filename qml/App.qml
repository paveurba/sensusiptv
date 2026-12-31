// the app: asks the core, keeps what the pages show, and says which page that is
import QtQuick 2.0

Item {
    id: app
    property string base: "http://127.0.0.1:47310/api/"
    property bool tile: false                     // the half screen
    property bool onScreen: true
    signal fullScreenAsked()
    property var film: [0, 0, 0, 0]               // where the picture belongs, in the app: x, y, width, height

    property color accent: "#5cc8ff"
    property color inkOnAccent: "#002233"
    property color lit: "#123a4d"

    property var st: null
    property var play: st ? st.play : null
    property var sounds: []                       // these only change when their content does: lists are built from them
    property var groups: null
    property int favourites: 0
    property int serial: -1
    property bool asking: false
    property int silent: 0
    property var pages: []                        // the way back: each { page, title, g }
    property var here: ({ page: "home" })
    property string toast: ""

    function request(method, path, done) {
        var xhr = new XMLHttpRequest()
        xhr.onreadystatechange = function () {
            if (xhr.readyState !== 4) return
            var o = null
            try { o = JSON.parse(xhr.responseText) } catch (e) { o = null }
            if (done) done(o)
        }
        xhr.open(method, base + path)
        xhr.send()
    }
    function send(path, done) { request("POST", path, function (r) { if (r && !r.ok) app.say(r.error); app.poll(); if (done) done(r) }) }
    function keep(name, v) { if (JSON.stringify(app[name]) !== JSON.stringify(v)) app[name] = v }
    function poll() {
        if (asking) return
        asking = true
        request("GET", "state", function (s) {
            asking = false
            if (!s) { silent++; return }
            silent = 0
            keep("sounds", s.play ? s.play.sounds : [])
            if (serial !== s.serial) { if (serial >= 0 && (here.page === "list" || here.page === "search")) home(); serial = s.serial; loadGroups() }
            if (here.page === "player" && !s.play) back()
            st = s
        })
    }
    function loadGroups() { request("GET", "groups", function (r) { if (r && r.ok) { favourites = r.favourites; keep("groups", r.groups) } }) }
    function say(text) { toast = text; toastTime.restart() }

    // ---- pages
    function go(to) { var p = pages.slice(0); p.push(here); pages = p; here = to }
    function back() { if (!pages.length) { here = { page: "home" }; return } var p = pages.slice(0), h = p.pop(); pages = p; here = h; loadGroups() }
    function home() { pages = []; here = { page: "home" } }
    function start(it, g, q) {
        send("play?k=" + it.k + "&s=" + serial + "&g=" + encodeURIComponent(g || "") + "&q=" + encodeURIComponent(q || ""), function (r) { if (r && r.ok && here.page !== "player") go({ page: "player" }) })
    }

    onOnScreenChanged: if (onScreen) poll()
    Timer { interval: app.here.page === "player" ? 350 : 700; repeat: true; triggeredOnStart: true; running: app.onScreen; onTriggered: app.poll() }
    Timer { id: toastTime; interval: Math.max(3000, app.toast.length * 80); onTriggered: app.toast = "" }

    Rectangle { anchors.fill: parent; color: "#131314" }
    Loader {
        id: body
        width: parent.width; height: parent.height - (bar.visible ? bar.height : 0)
        source: !app.st ? "" : app.here.page === "settings" ? "Settings.qml" : app.here.page === "source" ? "Source.qml" : app.here.page === "player" ? "Player.qml"
              : app.st.phase !== "ready" ? "Wait.qml" : app.here.page === "list" ? "List.qml" : app.here.page === "search" ? "Search.qml" : "Home.qml"
    }
    Bar { id: bar; visible: app.play !== null && app.here.page !== "player" && app.here.page !== "source"; anchors.bottom: parent.bottom; width: parent.width }

    T {
        visible: !app.st; anchors.centerIn: parent; width: parent.width - 80; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
        text: app.silent < 15 ? "Starting..." : "The app does not answer. Close it and open it again."
    }
    Rectangle {
        visible: app.toast !== ""; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        width: Math.min(parent.width - 40, said.implicitWidth + 56); height: said.height + 30; radius: 14; color: "#f0303134"
        T { id: said; anchors.centerIn: parent; width: Math.min(implicitWidth, app.width - 96); wrapMode: Text.Wrap; maximumLineCount: 4; horizontalAlignment: Text.AlignHCenter; text: app.toast }
    }                                             // takes no taps: what lies under it can still be pressed
}
