import QtQuick 2.0
import Sailfish.Silica 1.0

Page {
    id: page
    objectName: "mainPage"
    allowedOrientations: Orientation.All

    property bool askedName: false

    onStatusChanged: {
        if (status === PageStatus.Active && chat.firstLaunch && !askedName) {
            askedName = true
            askNameTimer.start()   // not while the page transition is still running
        }
    }

    Timer {
        id: askNameTimer
        interval: 0
        onTriggered: pageStack.push(Qt.resolvedUrl("NameDialog.qml"))
    }

    function openGroupDialog() {
        var dlg = pageStack.push(Qt.resolvedUrl("NewGroupDialog.qml"))
        dlg.accepted.connect(function() {
            var convId = chat.createGroup(dlg.selected)
            app.pushWhenReady(Qt.resolvedUrl("ChatPage.qml"), { convId: convId })
        })
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            MenuItem {
                text: qsTr("Blocked contacts")
                visible: chat.blockedPeers.length > 0
                onClicked: pageStack.push(Qt.resolvedUrl("BlockedPage.qml"))
            }
            MenuItem {
                text: qsTr("New group")
                enabled: chat.peers.length >= 2
                onClicked: page.openGroupDialog()
            }
            MenuItem {
                text: qsTr("Status")
                onClicked: pageStack.push(Qt.resolvedUrl("StatusDialog.qml"))
            }
            MenuItem {
                text: qsTr("Change my name")
                onClicked: pageStack.push(Qt.resolvedUrl("NameDialog.qml"))
            }
        }

        Column {
            id: column
            width: parent.width

            PageHeader {
                title: "Salut Salut"
                description: chat.userName
            }

            BackgroundItem {
                height: Theme.itemSizeExtraSmall
                onClicked: pageStack.push(Qt.resolvedUrl("StatusDialog.qml"))
                Row {
                    x: Theme.horizontalPageMargin
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.paddingMedium
                    StatusDot {
                        anchors.verticalCenter: parent.verticalCenter
                        dotColor: chat.statusColor
                    }
                    Label {
                        text: chat.statusDisplay
                        color: Theme.secondaryHighlightColor
                    }
                }
            }

            SectionHeader {
                text: qsTr("Conversations")
                visible: chat.conversations.length > 0
            }

            Repeater {
                model: chat.conversations
                delegate: ListItem {
                    id: convItem
                    contentHeight: Math.max(Theme.itemSizeMedium, convColumn.height + 2 * Theme.paddingMedium)
                    onClicked: pageStack.push(Qt.resolvedUrl("ChatPage.qml"), { convId: modelData.convId })

                    function remove() {
                        remorseDelete(function() { chat.deleteConversation(modelData.convId) })
                    }

                    menu: ContextMenu {
                        MenuItem {
                            text: modelData.muted ? qsTr("Enable notifications") : qsTr("Mute notifications")
                            onClicked: chat.toggleMute(modelData.convId)
                        }
                        MenuItem {
                            text: qsTr("Block")
                            visible: !modelData.isGroup
                            onClicked: chat.blockPeer(modelData.peerId)
                        }
                        MenuItem {
                            text: qsTr("Delete")
                            onClicked: convItem.remove()
                        }
                    }

                    StatusDot {
                        id: convDot
                        x: Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        dotColor: modelData.color
                    }

                    Column {
                        id: convColumn
                        anchors {
                            left: convDot.right
                            leftMargin: Theme.paddingMedium
                            right: badge.left
                            rightMargin: Theme.paddingMedium
                            verticalCenter: parent.verticalCenter
                        }
                        Row {
                            width: parent.width
                            spacing: Theme.paddingSmall
                            Label {
                                width: Math.min(implicitWidth, parent.width - timeLabel.width - muteLabel.width - 2 * parent.spacing)
                                text: modelData.title
                                truncationMode: TruncationMode.Fade
                                color: convItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                            }
                            Label {
                                id: muteLabel
                                text: modelData.muted ? "🔕" : ""
                                font.pixelSize: Theme.fontSizeExtraSmall
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Label {
                                id: timeLabel
                                text: modelData.sortKey > 0 ? Format.formatDate(modelData.lastTime, Formatter.TimepointRelative) : ""
                                font.pixelSize: Theme.fontSizeExtraSmall
                                color: Theme.secondaryColor
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                        Label {
                            width: parent.width
                            text: modelData.lastText !== "" ? modelData.lastText : modelData.text
                            truncationMode: TruncationMode.Fade
                            font.pixelSize: Theme.fontSizeSmall
                            color: convItem.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
                        }
                    }

                    Rectangle {
                        id: badge
                        anchors {
                            right: parent.right
                            rightMargin: Theme.horizontalPageMargin
                            verticalCenter: parent.verticalCenter
                        }
                        visible: modelData.unread > 0
                        width: visible ? Math.max(height, badgeLabel.implicitWidth + Theme.paddingMedium) : 0
                        height: badgeLabel.implicitHeight + Theme.paddingSmall
                        radius: height / 2
                        color: modelData.muted ? Theme.rgba(Theme.secondaryColor, 0.4) : Theme.highlightBackgroundColor
                        Label {
                            id: badgeLabel
                            anchors.centerIn: parent
                            text: modelData.unread
                            font.pixelSize: Theme.fontSizeExtraSmall
                            font.bold: true
                        }
                    }
                }
            }

            SectionHeader {
                text: qsTr("On this network")
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: chat.peers.length === 0
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                font.pixelSize: Theme.fontSizeSmall
                text: chat.online
                      ? qsTr("Nobody here yet. Open Salut Salut on another device connected to the same Wi-Fi network.")
                      : qsTr("Offline")
            }

            Repeater {
                model: chat.peers
                delegate: ListItem {
                    id: peerItem
                    contentHeight: Math.max(Theme.itemSizeSmall, peerColumn.height + 2 * Theme.paddingMedium)
                    onClicked: {
                        var convId = chat.conversationWithPeer(modelData.peerId)
                        pageStack.push(Qt.resolvedUrl("ChatPage.qml"), { convId: convId })
                    }
                    menu: ContextMenu {
                        MenuItem {
                            text: qsTr("Block")
                            onClicked: chat.blockPeer(modelData.peerId)
                        }
                    }
                    StatusDot {
                        id: peerDot
                        x: Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        dotColor: modelData.statusColor
                    }
                    Column {
                        id: peerColumn
                        anchors {
                            left: peerDot.right
                            leftMargin: Theme.paddingMedium
                            right: parent.right
                            rightMargin: Theme.horizontalPageMargin
                            verticalCenter: parent.verticalCenter
                        }
                        Label {
                            width: parent.width
                            text: modelData.name
                            truncationMode: TruncationMode.Fade
                            color: peerItem.highlighted ? Theme.highlightColor : Theme.primaryColor
                        }
                        Label {
                            width: parent.width
                            text: modelData.statusText
                            truncationMode: TruncationMode.Fade
                            font.pixelSize: Theme.fontSizeExtraSmall
                            color: Theme.secondaryColor
                        }
                    }
                }
            }
        }

        VerticalScrollDecorator { }
    }
}
