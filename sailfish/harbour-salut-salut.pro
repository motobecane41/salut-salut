TARGET = harbour-salut-salut

CONFIG += sailfishapp
QT += network

HEADERS += \
    src/chatmanager.h \
    src/mdns.h \
    src/messagemodel.h

SOURCES += \
    src/main.cpp \
    src/chatmanager.cpp \
    src/mdns.cpp \
    src/messagemodel.cpp

DISTFILES += \
    qml/harbour-salut-salut.qml \
    qml/cover/CoverPage.qml \
    qml/pages/*.qml \
    rpm/harbour-salut-salut.spec \
    rpm/harbour-salut-salut.changes \
    translations/*.ts \
    harbour-salut-salut.desktop

SAILFISHAPP_ICONS = 86x86 108x108 128x128 172x172

CONFIG += sailfishapp_i18n
TRANSLATIONS += translations/harbour-salut-salut-fr.ts
