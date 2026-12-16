import QtQuick 2.0
import Sailfish.Silica 1.0

CoverBackground {
    Column {
        anchors.centerIn: parent
        width: parent.width - 2 * Theme.paddingLarge
        spacing: Theme.paddingSmall

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: chat.totalUnread > 0
            text: chat.totalUnread
            font.pixelSize: Theme.fontSizeHuge
            color: Theme.highlightColor
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: chat.totalUnread > 0 ? qsTr("unread") : "Salut Salut"
            font.pixelSize: chat.totalUnread > 0 ? Theme.fontSizeMedium : Theme.fontSizeLarge
            color: chat.totalUnread > 0 ? Theme.secondaryHighlightColor : Theme.highlightColor
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            truncationMode: TruncationMode.Fade
            text: qsTr("%n nearby", "", chat.peers.length)
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryColor
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.paddingSmall
            Rectangle {
                width: Theme.paddingMedium
                height: width
                radius: width / 2
                color: chat.statusColor
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: chat.statusDisplay
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                truncationMode: TruncationMode.Fade
            }
        }
    }
}
