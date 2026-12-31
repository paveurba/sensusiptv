// the app: asks the core, keeps what the pages show, and says which page that is
import QtQuick 2.0

Item {
    id: app
    property string base: "http://127.0.0.1:47200/api/"
    property bool tile: false                     // the half screen
    property bool onScreen: true
    signal fullScreenAsked()
    property var film: [0, 0, 0, 0]               // where the picture of a film belongs, in the app: x, y, width, height

    property color accent: "#f0b429"
    property color inkOnAccent: "#2b1d00"

    property var st: null
    property var play: st ? st.play : null
    property var streams: []                      // these only change when their content does: lists are built from them
    property var libs: []
    property var servers: []
    property var users: []
    property var hubs: null
    property string hubsWhy: ""
    property double hubsAt: 0
    property int serial: -1
    property bool asking: false
    property int silent: 0
    property double gotAt: 0                      // when the state came
    property double tick: 0
    property var pages: []                        // the way back: each { page, title, path, look, of }
    property var here: ({ page: "home" })
    property string toast: ""
    property bool login: st !== null && st.phase === "login"
    property bool usable: st !== null && !login && (st.phase === "ready" || hubs !== null)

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
            tick = gotAt = new Date().getTime()
            keep("streams", s.play ? s.play.streams : []); keep("libs", s.libs); keep("servers", s.servers); keep("users", s.users)
            if (serial !== s.serial) { if (serial >= 0 && s.phase !== "ready") hubs = null; serial = s.serial; if (s.phase === "ready") { home(); loadHome() } }
            if (s.phase === "login") { hubs = null; if (here.page !== "home") home() }
            if (here.page === "player" && !s.play) back()
            st = s
            if (s.phase === "ready" && hubs === null && hubsWhy === "" && hubsAt === 0) loadHome()
        })
    }
    function loadHome() {
        hubsAt = new Date().getTime(); hubsWhy = ""
        request("GET", "home", function (r) {
            if (r && r.ok) keep("hubs", r.hubs)
            else { hubsWhy = r ? r.error : "No answer."; if (hubs === null) hubsAt = 1 }
        })
    }
    function say(text) { toast = text; toastTime.restart() }
    function img(path, w, h) { return path ? base.replace("/api/", "/img") + "?u=" + encodeURIComponent(path) + "&w=" + Math.round(w) + "&h=" + Math.round(h) : "" }

    // ---- pages
    function go(to) { var p = pages.slice(0); p.push(here); pages = p; here = to }
    function back() { if (!pages.length) { here = { page: "home" }; return } var p = pages.slice(0), h = p.pop(); pages = p; here = h; if (h.page === "home" && new Date().getTime() - hubsAt > 20000) loadHome() }
    function home() { pages = []; here = { page: "home" } }
    function openLib(l) { go({ page: "list", title: l.name, lib: l.id, kind: l.type, path: "/library/sections/" + l.id + "/all", look: l.type === "artist" ? "square" : "poster" }) }
    function open_(it, list) {
        var meta = "/library/metadata/" + it.k
        if (it.t === "movie" || it.t === "episode") go({ page: "detail", of: it, list: list || "" })
        else if (it.t === "show") go({ page: "list", title: it.n, path: meta + "/children", look: "poster", of: it })
        else if (it.t === "season") go({ page: "list", title: (it.p ? it.p + " - " : "") + it.n, path: meta + "/children", look: "episodes", of: it })
        else if (it.t === "artist") go({ page: "list", title: it.n, path: meta + "/children", look: "square", of: it })
        else if (it.t === "album") go({ page: "list", title: it.n, path: meta + "/children", look: "tracks", of: it })
        else if (it.t === "track") start(it.k, list || (it.pk ? "/library/metadata/" + it.pk + "/children" : ""), 0)
        else if (it.t === "playlist") go({ page: "list", title: it.n, path: it.path.indexOf("/items") > 0 ? it.path : "/playlists/" + it.k + "/items", look: it.pt === "audio" ? "tracks" : "episodes", of: it })
        else go({ page: "list", title: it.n, path: it.path, look: here.kind === "artist" ? "square" : "poster", kind: here.kind })
    }
    function start(id, list, shuffle, ms) {
        send("play?id=" + encodeURIComponent(id) + "&list=" + encodeURIComponent(list) + "&shuffle=" + (shuffle ? 1 : 0) + (ms === undefined ? "" : "&ms=" + ms), function (r) { if (r && r.ok && here.page !== "player") go({ page: "player" }) })
    }
    // ---- words
    function clock(ms) { var s = Math.max(0, Math.floor(ms / 1000)), h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60; s = s % 60; return (h ? h + ":" + (m < 10 ? "0" : "") : "") + m + ":" + (s < 10 ? "0" : "") + s }
    function length_(ms) { var m = Math.max(1, Math.round(ms / 60000)); return m >= 60 ? Math.floor(m / 60) + " h " + m % 60 + " min" : m + " min" }
    function under(it) {                          // the second line below a title
        if (it.t === "episode") return (it.pi ? "S" + it.pi + " E" + it.i + "  " : "") + it.n
        if (it.t === "album" || it.t === "track") return it.t === "track" ? (it.who || it.g || "") : (it.p || "")
        if (it.t === "season") return it.p || (it.lc ? it.lc + " episodes" : "")
        if (it.t === "show") return it.cc ? it.cc + (it.cc === 1 ? " season" : " seasons") : it.y ? String(it.y) : ""
        return it.y ? String(it.y) : it.lc ? it.lc + (it.lc === 1 ? " title" : " titles") : ""
    }
    function name_(it) { return it.t === "episode" && it.g ? it.g : it.n || "" }
    function seen(it) { return it.v > 0 && !it.o || (it.lc > 0 && it.vc >= it.lc) }

    onOnScreenChanged: if (onScreen) poll()
    Timer { interval: app.login || app.here.page === "player" ? 350 : 700; repeat: true; triggeredOnStart: true; running: app.onScreen; onTriggered: app.poll() }
    Timer { interval: 250; repeat: true; running: app.onScreen && app.play !== null && app.play.state === "playing"; onTriggered: app.tick = new Date().getTime() }
    Timer { id: toastTime; interval: Math.max(3000, app.toast.length * 80); onTriggered: app.toast = "" }
    property double ms: !play ? 0 : Math.min(play.dur > 0 ? play.dur : 1e12, play.ms + (play.state === "playing" ? Math.max(0, Math.min(2000, tick - gotAt)) : 0))

    Rectangle { anchors.fill: parent; color: "#131314" }
    Loader {
        id: body
        width: parent.width; height: parent.height - (bar.visible ? bar.height : 0)
        source: !app.st ? "" : app.login ? "Login.qml" : app.here.page === "settings" ? "Settings.qml" : !app.usable ? "Wait.qml" : app.here.page === "home" ? "Home.qml"
              : app.here.page === "list" ? "List.qml" : app.here.page === "detail" ? "Detail.qml" : app.here.page === "player" ? "Player.qml" : app.here.page === "queue" ? "Queue.qml" : app.here.page === "search" ? "Search.qml" : "People.qml"
    }
    Bar { id: bar; visible: app.play !== null && !app.login && app.here.page !== "player"; anchors.bottom: parent.bottom; width: parent.width }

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
