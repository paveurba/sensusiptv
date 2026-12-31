// an icon of a button, white
import QtQuick 2.0

Image {
    property string name: ""
    property int size: 32
    width: size; height: size; sourceSize.width: 64; sourceSize.height: 64
    smooth: true
    source: name === "" ? "" : "icons/" + name + ".png"
}
