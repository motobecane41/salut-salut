import QtQuick 2.0
import Sailfish.Silica 1.0

Dialog {
    id: dialog
    allowedOrientations: Orientation.All

    property var selected: []

    canAccept: selected.length >= 2

    function toggle(peerId) {
        var s = selected.slice()
        var i = s.indexOf(peerId)
        if (i >= 0)
            s.splice(i, 1)
        else
            s.push(peerId)
        selected = s
    }

    SilicaListView {
        anchors.fill: parent
        model: chat.peers

        header: DialogHeader {
            acceptText: qsTr("Create")
            title: qsTr("New group")
        }

        delegate: TextSwitch {
            text: modelData.name
            description: modelData.statusText
            automaticCheck: false
            checked: dialog.selected.indexOf(modelData.peerId) >= 0
            onClicked: dialog.toggle(modelData.peerId)
        }

        ViewPlaceholder {
            enabled: chat.peers.length < 2
            text: qsTr("At least two people must be online to create a group")
        }

        VerticalScrollDecorator { }
    }
}
