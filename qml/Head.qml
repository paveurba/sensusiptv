// the top of a page: back, and its name
import QtQuick 2.0

Item {
    id: head
    property string title: ""
    property int taken: 20                        // so much is taken there
    signal back()
    width: parent ? parent.width : 0; height: app.tile ? 68 : 84
    Btn { objectName: "back"; x: 8; anchors.verticalCenter: parent.verticalCenter; kind: "icon"; icon: "arrow_back"; onClicked: head.back() }
    T { x: 88; kind: "title"; font.pixelSize: app.tile ? 28 : 32; width: parent.width - 88 - head.taken; anchors.verticalCenter: parent.verticalCenter; text: head.title }
}
