import QtQuick 2.0
import Sailfish.Silica 1.0

Page {
    allowedOrientations: Orientation.All

    SilicaListView {
        id: list
        anchors.fill: parent
        model: chat.blockedPeers

        header: PageHeader {
            title: qsTr("Blocked contacts")
        }

        delegate: ListItem {
            id: blockedItem
            contentHeight: Theme.itemSizeSmall
            menu: ContextMenu {
                MenuItem {
                    text: qsTr("Unblock")
                    onClicked: chat.unblockPeer(modelData.peerId)
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.name
                truncationMode: TruncationMode.Fade
                color: blockedItem.highlighted ? Theme.highlightColor : Theme.primaryColor
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: qsTr("Nobody is blocked")
        }
    }
}
