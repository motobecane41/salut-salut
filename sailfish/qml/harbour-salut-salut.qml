import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.Notifications 1.0
import "pages"

ApplicationWindow {
    id: app

    initialPage: Component { MainPage { } }
    cover: Qt.resolvedUrl("cover/CoverPage.qml")
    allowedOrientations: defaultAllowedOrientations

    // One notification per conversation, updated in place
    property var notifications: ({})
    property var pendingPush: null

    // Test switch, like -name / -id: "-open [conversationId]" brings the window to the
    // front at startup (a launch from ssh starts in the background) and opens that chat
    Timer {
        id: startupOpen
        property string convId
        interval: 500
        onTriggered: {
            app.activate()
            if (convId !== "")
                app.openConversation(convId)
        }
    }
    Component.onCompleted: {
        var args = Qt.application.arguments
        var i = args.indexOf("-open")
        if (i >= 0) {
            if (i + 1 < args.length && args[i + 1].charAt(0) !== "-")
                startupOpen.convId = args[i + 1]
            startupOpen.start()
        }
    }

    function pushWhenReady(url, props) {
        if (pageStack.busy) {
            pendingPush = { url: url, props: props }
        } else {
            pageStack.push(url, props)
        }
    }

    Connections {
        target: pageStack
        onBusyChanged: {
            if (!pageStack.busy && app.pendingPush) {
                var p = app.pendingPush
                app.pendingPush = null
                pageStack.push(p.url, p.props)
            }
        }
    }

    function openConversation(convId) {
        if (chat.currentConversation === convId)
            return
        var main = pageStack.find(function(page) { return page.objectName === "mainPage" })
        if (main && pageStack.currentPage !== main)
            pageStack.pop(main, PageStackAction.Immediate)
        pushWhenReady(Qt.resolvedUrl("pages/ChatPage.qml"), { convId: convId })
    }

    function clearNotification(convId) {
        var n = notifications[convId]
        if (n) {
            n.close()
        }
    }

    Component {
        id: notificationComponent
        Notification {
            property string convId
            appName: "Salut Salut"
            appIcon: "/usr/share/icons/hicolor/86x86/apps/harbour-salut-salut.png"
            category: "x-nemo.messaging.im"
            remoteActions: [ { "name": "default", "displayName": qsTr("Open") } ]
            onClicked: {
                app.activate()
                app.openConversation(convId)
            }
        }
    }

    Connections {
        target: chat
        onNotificationRequested: {
            var n = app.notifications[convId]
            if (!n) {
                n = notificationComponent.createObject(app, { convId: convId })
                app.notifications[convId] = n
            }
            n.summary = title
            n.body = body
            n.previewSummary = title
            n.previewBody = body
            n.publish()
        }
        onCurrentConversationChanged: app.clearNotification(chat.currentConversation)
    }

    onApplicationActiveChanged: {
        if (applicationActive && chat.currentConversation !== "")
            clearNotification(chat.currentConversation)
    }
}
