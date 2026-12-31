// no channels yet
import QtQuick 2.0

Item {
    id: w
    property bool loading: app.st !== null && app.st.phase === "loading"
    Column {
        anchors.centerIn: parent; width: parent.width - 80; spacing: app.tile ? 12 : 24
        Ic { visible: !app.tile; anchors.horizontalCenter: parent.horizontalCenter; size: 96; opacity: 0.6; name: "tv" }
        T { width: parent.width; kind: "head"; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: w.loading ? "Fetching the playlist..." : app.st.why !== "" ? app.st.why : "Add your playlist (M3U)" }
        T { visible: !w.loading; width: parent.width; kind: "small"; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: "Put a file .m3u or .m3u8 on a USB stick, outside of any folder, or type the address of the playlist. The app has no channels of its own." }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
            Btn { objectName: "usb"; visible: !w.loading; kind: "fill"; label: "From USB"; onClicked: app.send("usb") }
            Btn { objectName: "address"; label: "Address"; onClicked: app.go({ page: "source" }) }
            Btn { objectName: "again"; visible: !w.loading && app.st.source !== ""; label: "Try again"; onClicked: app.send("refresh") }
            Btn { objectName: "settings"; kind: "icon"; icon: "settings"; onClicked: app.go({ page: "settings" }) }
        }
    }
}
