#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickView>
#include <QScopedPointer>
#include <QtQml>

#include <sailfishapp.h>

#include "chatmanager.h"
#include "messagemodel.h"

int main(int argc, char *argv[])
{
    QScopedPointer<QGuiApplication> app(SailfishApp::application(argc, argv));
    // Must match OrganizationName / ApplicationName in the desktop file (Sailjail)
    app->setOrganizationName("com.kdetude");
    app->setApplicationName("harbour-salut-salut");

    // Same test switches as the Swift app: -name "Alice" -id "alice-test"
    QString overrideName, overrideId;
    const QStringList args = app->arguments();
    int i = args.indexOf("-name");
    if (i >= 0 && i + 1 < args.size())
        overrideName = args.at(i + 1);
    i = args.indexOf("-id");
    if (i >= 0 && i + 1 < args.size())
        overrideId = args.at(i + 1);

    qmlRegisterUncreatableType<MessageModel>("com.kdetude.salut", 1, 0, "MessageModel", "from chat.messages");

    ChatManager chat(overrideName, overrideId);
    chat.goOnline();

    QScopedPointer<QQuickView> view(SailfishApp::createView());
    view->rootContext()->setContextProperty("chat", &chat);
    view->setSource(SailfishApp::pathToMainQml());
    view->show();

    return app->exec();
}
