import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0

Page {
    id: page
    allowedOrientations: Orientation.All

    property string convId
    // Text shared from another app, put in the message field to check before sending
    property string draftText
    property var info: { chat.revision; return chat.conversationInfo(convId) }
    property bool canSend: info.canSend && (info.online || info.isGroup)

    Component.onCompleted: {
        chat.currentConversation = convId
        if (draftText !== "")
            input.text = draftText
    }
    Component.onDestruction: {
        if (chat.currentConversation === convId)
            chat.currentConversation = ""
    }
    onStatusChanged: {
        if (status === PageStatus.Active)
            chat.currentConversation = convId
    }

    Component {
        id: filePicker
        ContentPickerPage {
            title: qsTr("Send a file")
            onSelectedContentPropertiesChanged: {
                if (selectedContentProperties && selectedContentProperties.filePath)
                    chat.sendFile(selectedContentProperties.filePath)
            }
        }
    }

    Timer {
        id: scrollTimer
        interval: 30
        onTriggered: list.positionViewAtEnd()
    }

    SilicaListView {
        id: list
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            bottom: inputPanel.top
        }
        clip: true
        model: chat.messages
        onCountChanged: scrollTimer.restart()
        onHeightChanged: scrollTimer.restart()
        Component.onCompleted: scrollTimer.restart()

        header: PageHeader {
            title: page.info.title
            description: page.info.text   // a group title already lists its members
        }

        PullDownMenu {
            MenuItem {
                text: page.info.muted ? qsTr("Enable notifications") : qsTr("Mute notifications")
                onClicked: chat.toggleMute(page.convId)
            }
            MenuItem {
                text: qsTr("Send a file")
                enabled: page.canSend
                onClicked: pageStack.push(filePicker)
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: qsTr("No messages yet")
            hintText: page.canSend ? qsTr("Say hello!") : ""
        }

        delegate: ListItem {
            id: item
            width: list.width
            contentHeight: system ? sysLabel.height + 2 * Theme.paddingMedium
                                  : bubble.height + Theme.paddingSmall
            enabled: !system
            onClicked: {
                if (isFile && filePath !== "" && progress >= 1)
                    Qt.openUrlExternally("file://" + filePath)
            }
            menu: ContextMenu {
                MenuItem {
                    text: qsTr("Copy")
                    visible: !isFile
                    onClicked: Clipboard.text = content
                }
                MenuItem {
                    text: qsTr("Open")
                    visible: isFile && filePath !== "" && progress >= 1
                    onClicked: Qt.openUrlExternally("file://" + filePath)
                }
            }

            Label {
                id: sysLabel
                visible: system
                anchors.centerIn: parent
                width: parent.width - 2 * Theme.horizontalPageMargin
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: content
                font.pixelSize: Theme.fontSizeExtraSmall
                font.italic: true
                color: Theme.secondaryColor
            }

            // invisible, only to size the bubble to its content
            Label { id: measureText; visible: false; text: content; font.pixelSize: Theme.fontSizeSmall }
            Label { id: measureSender; visible: false; text: senderName; font.pixelSize: Theme.fontSizeExtraSmall }
            Label { id: measureFile; visible: false; text: fileName; font.pixelSize: Theme.fontSizeSmall }

            Rectangle {
                id: bubble
                visible: !system
                y: Theme.paddingSmall / 2
                x: fromMe ? parent.width - width - Theme.horizontalPageMargin : Theme.horizontalPageMargin
                property real maxContent: item.width * 0.78 - 2 * Theme.paddingMedium
                width: Math.min(maxContent, Math.max(isFile ? fileRow.implicitWidth : measureText.implicitWidth,
                                                      showSender ? measureSender.implicitWidth : 0,
                                                      metaLabel.implicitWidth)) + 2 * Theme.paddingMedium
                height: bubbleColumn.height + 2 * Theme.paddingSmall
                radius: Theme.paddingLarge
                color: fromMe ? Theme.rgba(Theme.highlightBackgroundColor, 0.45)
                              : Theme.rgba(Theme.primaryColor, 0.1)

                Column {
                    id: bubbleColumn
                    x: Theme.paddingMedium
                    y: Theme.paddingSmall
                    width: bubble.width - 2 * Theme.paddingMedium

                    Label {
                        visible: showSender
                        width: parent.width
                        text: senderName
                        truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeExtraSmall
                        font.bold: true
                        color: Theme.highlightColor
                    }

                    LinkedLabel {
                        visible: !isFile
                        width: parent.width
                        plainText: content
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSizeSmall
                        color: Theme.primaryColor
                    }

                    Row {
                        id: fileRow
                        visible: isFile
                        spacing: Theme.paddingSmall
                        Icon {
                            id: fileIcon
                            source: "image://theme/icon-m-file-document"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Column {
                            // sized from standalone measures: binding to its own implicitWidth loops
                            width: Math.min(Math.max(measureFile.implicitWidth, fileSizeLabel.implicitWidth),
                                            bubble.maxContent - fileIcon.width - fileRow.spacing)
                            anchors.verticalCenter: parent.verticalCenter
                            Label {
                                width: parent.width
                                text: fileName
                                truncationMode: TruncationMode.Fade
                                font.pixelSize: Theme.fontSizeSmall
                            }
                            Label {
                                id: fileSizeLabel
                                text: progress < 1 ? fileSize + " · " + Math.round(progress * 100) + " %" : fileSize
                                font.pixelSize: Theme.fontSizeExtraSmall
                                color: Theme.secondaryColor
                            }
                        }
                    }

                    Rectangle {
                        visible: isFile && progress < 1
                        width: parent.width * progress
                        height: Theme.paddingSmall / 2
                        color: Theme.highlightColor
                    }

                    Label {
                        id: metaLabel
                        anchors.right: parent.right
                        text: Format.formatDate(timestamp, Formatter.TimeValue)
                              + (delivery === "delivered" ? "  ✓✓" : delivery === "sent" ? "  ✓" : "")
                        font.pixelSize: Theme.fontSizeTiny
                        color: Theme.secondaryColor
                    }
                }
            }
        }

        VerticalScrollDecorator { }
    }

    Item {
        id: inputPanel
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        height: Math.max(input.height, sendButton.height) + Theme.paddingSmall

        IconButton {
            id: attachButton
            anchors {
                left: parent.left
                leftMargin: Theme.paddingSmall
                bottom: parent.bottom
                bottomMargin: Theme.paddingMedium
            }
            icon.source: "image://theme/icon-m-attach"
            enabled: page.canSend
            onClicked: pageStack.push(filePicker)
        }

        TextArea {
            id: input
            anchors {
                left: attachButton.right
                right: sendButton.left
                bottom: parent.bottom
            }
            enabled: page.canSend
            placeholderText: page.canSend ? qsTr("Message")
                                          : (page.info.online ? qsTr("%1 is unavailable").arg(page.info.title)
                                                              : qsTr("%1 is offline").arg(page.info.title))
            labelVisible: false
        }

        IconButton {
            id: sendButton
            anchors {
                right: parent.right
                rightMargin: Theme.paddingSmall
                bottom: parent.bottom
                bottomMargin: Theme.paddingMedium
            }
            icon.source: "image://theme/icon-m-send"
            enabled: page.canSend && input.text.trim().length > 0
            onClicked: {
                chat.sendMessage(input.text)
                input.text = ""
            }
        }
    }
}
