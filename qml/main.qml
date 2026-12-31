// Player for Plex (unofficial) - the whole screen of the unit, see-through, with the app inside the area it was given.
//
// The window always covers all 768 x 1024 pixels and never moves (view/shell.cpp). The unit says where on it the app may
// draw: 748 x 576 on the home screen (the half screen), 748 x 856 in full screen. On the home screen the unit's own banner
// lies over the top 179 pixels of that and takes the touches there; touchY tells where the free part starts, and the
// background goes on behind it. The view sets the safe... and touchY properties; until then the app fills the window.
import QtQuick 2.0

Item {
    id: plane
    width: 768; height: 1024

    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 0
    property int safeHeight: 0
    property int touchY: 0
    property int banner: (layoutState === 3 && touchY > safeY && touchY < safeY + safeHeight - 100) ? touchY - safeY : 0
    property int layoutState: 0                   // 3: a place on the home screen, 4: full screen, 0: not told
    signal fullScreenAsked()                      // these three go to view/shell.cpp
    signal command(int what, int value)
    signal picture(int px, int py, int pw, int ph)      // where a film's picture belongs; it is drawn over everything here

    Rectangle {
        x: plane.safeX; y: plane.safeY; width: core.width; height: core.height + plane.banner; color: "#131314"
        Text { visible: plane.banner > 0; x: 20; y: plane.banner - height - 10; text: "Plex"; color: "#e3e3e3"; font.pixelSize: 34; font.bold: true }
    }
    App {
        id: core
        x: plane.safeX; y: plane.safeY + plane.banner
        width: plane.safeWidth > 0 ? plane.safeWidth : plane.width
        height: plane.safeHeight > 0 ? plane.safeHeight - plane.banner : plane.height
        tile: plane.layoutState === 3
        onScreen: plane.layoutState === 0 || plane.layoutState === 3 || plane.layoutState === 4
        onFullScreenAsked: plane.fullScreenAsked()
        onFilmChanged: plane.tell()
        onXChanged: plane.tell()
        onYChanged: plane.tell()
    }
    function tell() { var f = core.film; if (f[2] > 0) picture(Math.round(core.x + f[0]), Math.round(core.y + f[1]), Math.round(f[2]), Math.round(f[3])); else picture(0, 0, 0, 0) }
}
