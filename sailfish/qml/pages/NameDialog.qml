import QtQuick 2.0
import Sailfish.Silica 1.0

Dialog {
    allowedOrientations: Orientation.All
    canAccept: nameField.text.trim().length > 0
    onAccepted: chat.setUserName(nameField.text)

    Column {
        width: parent.width

        DialogHeader {
            acceptText: qsTr("Save")
            title: qsTr("Your name")
        }

        TextField {
            id: nameField
            width: parent.width
            text: chat.userName
            label: qsTr("Name shown to others")
            placeholderText: qsTr("Your name")
            focus: true
            EnterKey.enabled: text.trim().length > 0
            EnterKey.iconSource: "image://theme/icon-m-enter-accept"
            EnterKey.onClicked: accept()
        }

        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * Theme.horizontalPageMargin
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryHighlightColor
            text: qsTr("No account, no server: people on the same network see you under this name.")
        }
    }
}
