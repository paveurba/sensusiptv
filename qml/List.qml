// the channels of a group
import QtQuick 2.0

Item {
    id: pg
    Head { id: head; title: app.here.title || ""; onBack: app.back() }
    Rows { y: head.height; width: parent.width; height: parent.height - y; g: app.here.g || "" }
}
