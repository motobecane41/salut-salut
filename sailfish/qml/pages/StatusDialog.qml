import QtQuick 2.0
import Sailfish.Silica 1.0

Dialog {
    id: dialog
    allowedOrientations: Orientation.All

    property string kind: chat.statusKind

    canAccept: kind !== "custom" || customField.text.trim().length > 0
    onAccepted: chat.setStatus(kind, customField.text)

    Column {
        width: parent.width

        DialogHeader {
            acceptText: qsTr("Save")
            title: qsTr("Status")
        }

        TextSwitch {
            text: qsTr("Online")
            automaticCheck: false
            checked: dialog.kind === "online"
            onClicked: dialog.kind = "online"
        }
        TextSwitch {
            text: qsTr("Unavailable")
            description: qsTr("Still visible, but nobody can start a one-to-one chat with you. Group messages arrive silently.")
            automaticCheck: false
            checked: dialog.kind === "unavailable"
            onClicked: dialog.kind = "unavailable"
        }
        TextSwitch {
            text: qsTr("Custom status")
            automaticCheck: false
            checked: dialog.kind === "custom"
            onClicked: {
                dialog.kind = "custom"
                customField.forceActiveFocus()
            }
        }
        TextField {
            id: customField
            width: parent.width
            visible: dialog.kind === "custom"
            text: chat.statusText
            placeholderText: qsTr("e.g. In a meeting")
            label: qsTr("Custom status")
            EnterKey.enabled: text.trim().length > 0
            EnterKey.iconSource: "image://theme/icon-m-enter-accept"
            EnterKey.onClicked: dialog.accept()
        }
    }
}
