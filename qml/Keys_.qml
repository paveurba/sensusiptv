// the keyboard on the screen: the unit offers apps none. Search finds letters with marks without them
import QtQuick 2.0

Column {
    id: keys
    property int high: 60
    property bool address: false                  // with the signs of addresses
    signal press(string key)
    spacing: 7
    Repeater {
        model: (keys.address ? [[".","/",":","-","_","?","=","&","%","@"]] : []).concat([["1","2","3","4","5","6","7","8","9","0"], ["q","w","e","r","t","y","u","i","o","p"], ["a","s","d","f","g","h","j","k","l","'"], ["z","x","c","v","b","n","m",keys.address ? "~" : "SPACE","DEL"]])
        Row {
            id: line
            property var row_: modelData
            spacing: 7
            Repeater {
                model: line.row_
                Rectangle {
                    objectName: "key:" + modelData
                    property real one: (keys.width - 63) / 10
                    width: modelData === "SPACE" ? one * 2 + 7 : one; height: keys.high; radius: 10
                    color: hit.pressed ? "#8e918f" : modelData.length > 1 ? "#444746" : "#303134"
                    Ic { visible: modelData === "DEL"; anchors.centerIn: parent; size: 32; name: "backspace" }
                    Text { visible: modelData !== "DEL"; anchors.centerIn: parent; color: "#e3e3e3"; font.pixelSize: modelData === "SPACE" ? 20 : 30; text: modelData === "SPACE" ? "space" : modelData }
                    MouseArea { id: hit; anchors.fill: parent; onClicked: keys.press(modelData === "SPACE" ? " " : modelData) }
                }
            }
        }
    }
}
