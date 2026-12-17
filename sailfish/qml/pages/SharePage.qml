import QtQuick 2.0
import Sailfish.Silica 1.0

// Opened from the system Share menu: pick the conversation that receives
// what was shared. Text goes into the message field so it can be checked
// before sending; files are sent right away.
Page {
    id: page
    allowedOrientations: Orientation.All

    // [{ text: "..." } or { filePath: "/..." }]
    property var items: []
    property string error: ""

    readonly property int fileCount: {
        var n = 0
        for (var i = 0; i < items.length; ++i)
            if (items[i].filePath) ++n
        return n
    }

    function deliver(convId) {
        var info = chat.conversationInfo(convId)
        if (!(info.canSend && (info.online || info.isGroup))) {
            error = info.online ? qsTr("%1 is unavailable").arg(info.title)
                                : qsTr("%1 is offline").arg(info.title)
            return
        }
        chat.currentConversation = convId
        var texts = []
        var failed = 0
        for (var i = 0; i < items.length; ++i) {
            if (items[i].filePath) {
                if (!chat.sendFile(items[i].filePath))
                    ++failed
            } else if (items[i].text) {
                texts.push(items[i].text)
            }
        }
        pageStack.replace(Qt.resolvedUrl("ChatPage.qml"),
                          { convId: convId, draftText: texts.join("\n") })
        if (failed > 0)
            app.showShareError(qsTr("%n file(s) could not be sent", "", failed))
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        Column {
            id: column
            width: parent.width

            PageHeader {
                title: qsTr("Share with")
                description: page.fileCount > 0 ? qsTr("%n file(s)", "", page.fileCount)
                                                 : qsTr("Text")
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: page.error !== ""
                text: page.error
                wrapMode: Text.Wrap
                color: Theme.errorColor
            }

            SectionHeader {
                text: qsTr("Conversations")
                visible: chat.conversations.length > 0
            }

            Repeater {
                model: chat.conversations
                delegate: BackgroundItem {
                    height: Theme.itemSizeSmall
                    onClicked: page.deliver(modelData.convId)
                    StatusDot {
                        id: convDot
                        x: Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        dotColor: modelData.color
                    }
                    Label {
                        anchors {
                            left: convDot.right
                            leftMargin: Theme.paddingMedium
                            right: parent.right
                            rightMargin: Theme.horizontalPageMargin
                            verticalCenter: parent.verticalCenter
                        }
                        text: modelData.title
                        truncationMode: TruncationMode.Fade
                        color: highlighted ? Theme.highlightColor : Theme.primaryColor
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
                delegate: BackgroundItem {
                    height: Theme.itemSizeSmall
                    onClicked: page.deliver(chat.conversationWithPeer(modelData.peerId))
                    StatusDot {
                        id: peerDot
                        x: Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        dotColor: modelData.statusColor
                    }
                    Label {
                        anchors {
                            left: peerDot.right
                            leftMargin: Theme.paddingMedium
                            right: parent.right
                            rightMargin: Theme.horizontalPageMargin
                            verticalCenter: parent.verticalCenter
                        }
                        text: modelData.name
                        truncationMode: TruncationMode.Fade
                        color: highlighted ? Theme.highlightColor : Theme.primaryColor
                    }
                }
            }
        }

        VerticalScrollDecorator { }
    }
}
