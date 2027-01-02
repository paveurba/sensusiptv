import QtQuick 2.0

Item {
    id: pg
    property var s: app.st ? app.st.set : null
    function put(k, v) { app.send("set?key=" + k + "&value=" + v) }
    Head { id: head; title: "Settings"; onBack: app.back() }
    Flickable {
        y: head.height; width: parent.width; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds
        contentWidth: width; contentHeight: col.height + 30; flickableDirection: Flickable.VerticalFlick
        Column {
            id: col
            x: 20; width: parent.width - 40; spacing: 12
            T { kind: "head"; text: "Playlist" }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; text: !app.st ? "" : (app.st.busy ? "Fetching it..." : app.st.why !== "" ? app.st.why : app.st.channels + " channels") + (app.st.source !== "" ? "  It is fetched anew at each start." : app.st.channels ? "  It came from a file." : "") }
            Row { spacing: 12
                Btn { objectName: "usb"; label: "From USB"; onClicked: app.send("usb", function (r) { if (r && r.ok) app.say("The playlist was taken over.") }) }
                Btn { objectName: "address"; label: "Address"; onClicked: app.go({ page: "source" }) }
                Btn { objectName: "refresh"; visible: app.st !== null && app.st.source !== ""; label: "Fetch now"; onClicked: app.send("refresh") }
            }
            T { kind: "head"; text: "Quality, where a channel offers several" }
            Chips { width: parent.width; tag: "quality"; names: ["Standard", "Little data", "HD"]; chosen: pg.s ? pg.s.quality : 0; onPicked: pg.put("quality", n) }
            T { kind: "head"; text: "Decoder for the picture" }
            Chips { width: parent.width; tag: "decoder"; names: ["Automatic", "The app's", "The car's"]; chosen: pg.s ? pg.s.decoder : 0; onPicked: pg.put("decoder", n) }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; text: ["The app's own for standard pictures, the car's for HD.", "Only the app's own. HD will stutter.", "The car's. If it does not work, the app's own takes over."][pg.s ? pg.s.decoder : 0] }
            T { kind: "head"; text: "Picture while the car moves" }
            Chips { width: 380; tag: "stands"; names: ["Always", "Passengers"]; chosen: pg.s ? pg.s.stands : 1; onPicked: pg.put("stands", n) }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; text: pg.s && !pg.s.stands ? "Always: the picture also shows while driving. The driver must not watch it." : "While the car moves there is sound only, until a passenger taps \"I'm not the driver\". That is asked once per drive: again after the car has stood for 10 minutes." }
            T { kind: "head"; text: "Show the channel on the driver display" }
            Chips { width: 300; tag: "display"; names: ["No", "Yes"]; chosen: pg.s ? pg.s.display : 1; onPicked: pg.put("display", n) }
            T { kind: "head"; text: "If something does not work" }
            Btn { objectName: "report"; label: "Save a report to USB"; onClicked: app.send("report", function (r) { if (r && r.ok) app.say("UpaTV-report.txt was written to the USB stick.") }) }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; text: "It says how fetching and decoding went, without channels or addresses." }
            T { width: parent.width; kind: "small"; wrapMode: Text.Wrap; lineHeight: 1.15
                text: "UpaTV " + (app.st ? app.st.version : "") + ". It has no channels of its own: use playlists you have the right to watch. It uses the car's internet connection; an hour takes about 0.6 GB in standard quality and up to 3 GB in HD. The playlist is kept in the car.\nGPL 3.0, made from aaayd's Plex client for Sensus. Icons: Google (Apache 2.0). Picture decoder: FFmpeg (LGPL 2.1), TLS: BearSSL (MIT)." }
        }
    }
}
