import QtQuick 2.0
import Sailfish.Silica 1.0

Rectangle {
    property alias dotColor: dot.color
    width: Theme.paddingLarge
    height: width
    radius: width / 2
    color: "transparent"
    Rectangle {
        id: dot
        anchors.centerIn: parent
        width: parent.width * 0.7
        height: width
        radius: width / 2
    }
}
