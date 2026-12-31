// no server yet, or none any more
import QtQuick 2.0

Item {
    id: w
    property bool off: app.st !== null && app.st.phase === "offline"
    property bool loading: !off
    Column {
        anchors.centerIn: parent; width: parent.width - 100; spacing: app.tile ? 14 : 24
        Ic { anchors.horizontalCenter: parent.horizontalCenter; size: app.tile ? 64 : 96; opacity: 0.6; name: w.off ? "cloud_off" : "dns"
            SequentialAnimation on opacity { running: w.loading; loops: Animation.Infinite; NumberAnimation { to: 0.2; duration: 700 } NumberAnimation { to: 0.8; duration: 700 } } }
        T { width: parent.width; kind: "head"; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: w.off ? app.st.why : "Looking for your server..." }
        T { visible: w.off; width: parent.width; kind: "small"; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: "It is tried again by itself." }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; spacing: 14
            Btn { objectName: "again"; visible: w.off; kind: "fill"; label: "Try now"; onClicked: app.send("refresh") }
            Btn { objectName: "settings"; label: "Settings"; onClicked: app.go({ page: "settings" }) }
        }
    }
}
