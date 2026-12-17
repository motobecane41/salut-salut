#ifndef CHATMANAGER_H
#define CHATMANAGER_H

#include <QHash>
#include <QHostAddress>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "messagemodel.h"

class Mdns;
class QTcpServer;
class QTcpSocket;
class QTimer;

// Port of ChatManager.swift / chat_manager.py. Same wire protocol: newline-delimited
// JSON NetworkMessage over TCP, peers discovered as "_salut._tcp" via mDNS.
class ChatManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString peerId READ peerId CONSTANT)
    Q_PROPERTY(bool firstLaunch READ firstLaunch CONSTANT)
    Q_PROPERTY(QString userName READ userName NOTIFY profileChanged)
    Q_PROPERTY(QString statusKind READ statusKind NOTIFY profileChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY profileChanged)
    Q_PROPERTY(QString statusDisplay READ statusDisplay NOTIFY profileChanged)
    Q_PROPERTY(QString statusColor READ statusColor NOTIFY profileChanged)
    Q_PROPERTY(bool online READ online NOTIFY onlineChanged)

    Q_PROPERTY(QVariantList peers READ peers NOTIFY modelChanged)
    Q_PROPERTY(QVariantList conversations READ conversations NOTIFY modelChanged)
    Q_PROPERTY(QVariantList blockedPeers READ blockedPeers NOTIFY modelChanged)
    Q_PROPERTY(int totalUnread READ totalUnread NOTIFY modelChanged)
    Q_PROPERTY(int revision READ revision NOTIFY modelChanged)

    Q_PROPERTY(QString currentConversation READ currentConversation WRITE setCurrentConversation NOTIFY currentConversationChanged)
    Q_PROPERTY(MessageModel *messages READ messages CONSTANT)
    Q_PROPERTY(QString downloadsPath READ downloadsPath CONSTANT)

public:
    explicit ChatManager(const QString &overrideName = QString(), const QString &overrideId = QString(),
                         QObject *parent = nullptr);
    ~ChatManager();

    QString peerId() const { return m_peerId; }
    bool firstLaunch() const { return m_firstLaunch; }
    QString userName() const { return m_userName; }
    QString statusKind() const { return m_statusKind; }
    QString statusText() const { return m_statusText; }
    QString statusDisplay() const;
    QString statusColor() const;
    bool online() const { return m_online; }

    QVariantList peers() const;
    QVariantList conversations() const;
    QVariantList blockedPeers() const;
    int totalUnread() const;
    int revision() const { return m_revision; }

    QString currentConversation() const { return m_current; }
    void setCurrentConversation(const QString &convId);
    MessageModel *messages() const { return m_model; }
    QString downloadsPath() const;

    Q_INVOKABLE void goOnline();
    Q_INVOKABLE void goOffline();
    Q_INVOKABLE void setUserName(const QString &name);
    Q_INVOKABLE void setStatus(const QString &kind, const QString &customText = QString());

    Q_INVOKABLE QString conversationWithPeer(const QString &peerId);
    Q_INVOKABLE QString createGroup(const QStringList &peerIds);
    Q_INVOKABLE QVariantMap conversationInfo(const QString &convId) const;
    Q_INVOKABLE void sendMessage(const QString &text);
    Q_INVOKABLE bool sendFile(const QString &path);
    Q_INVOKABLE void toggleMute(const QString &convId);
    Q_INVOKABLE void deleteConversation(const QString &convId);
    Q_INVOKABLE void blockPeer(const QString &peerId);
    Q_INVOKABLE void unblockPeer(const QString &peerId);

signals:
    void profileChanged();
    void onlineChanged();
    void modelChanged();
    void currentConversationChanged();
    void notificationRequested(const QString &title, const QString &body, const QString &convId);

private:
    struct Peer {
        QString id;
        QString name;
        QString status;   // encoded: online / unavailable / custom:<text>
        QHostAddress host;
        quint16 port = 0;
    };

    // identity / persistence
    void loadIdentity(const QString &overrideName, const QString &overrideId);
    void saveIdentity();
    QString dataDir() const;
    QString historyPath() const;
    void loadHistory();
    void scheduleSave();
    void saveHistory();

    // discovery
    void onServicesChanged();
    QMap<QString, QString> txtRecord() const;
    QString instanceLabel() const;

    // connections
    void onNewConnection();
    void setupSocket(QTcpSocket *socket);
    void onReadyRead(QTcpSocket *socket);
    void onSocketGone(QTcpSocket *socket);
    void connectToPeer(const QString &peerId);
    bool sendTo(const QString &peerId, const QByteArray &line);
    QByteArray wire(const QString &type, const QStringList &recipients, const QString &content,
                    const QJsonValue &fileInfo = QJsonValue(), const QString &messageId = QString()) const;
    void broadcastPresence();

    // receiving
    void handleWire(const QJsonObject &msg, QTcpSocket *socket);
    void handleAck(const QString &messageId, const QString &fromPeer);
    void handleFileData(const QJsonObject &msg, const QJsonObject &info, const QString &convId);
    void handleFileComplete(const QJsonObject &msg, const QJsonObject &info, const QString &convId);

    // helpers
    void appendMessage(const QString &convId, const ChatMessage &m);
    void appendPresenceMessage(const QString &peerId, const QString &text, bool back);
    void collapsePresenceRuns();
    void conversationsTouched(const QString &convId = QString());
    void maybeNotify(const QString &convId, const QString &title, const QString &body);
    void markRead(const QString &convId);
    bool appActive() const;
    QString displayName(const QString &convId) const;
    QString nameFor(const QString &peerId) const;
    QStringList otherParticipants(const QString &convId) const;
    QVariantMap statusFor(const QString &convId) const;
    int unreadCount(const QString &convId) const;

    static QString newUuid();
    static QString conversationId(QSet<QString> participants);
    static QString decodeStatusKind(const QString &encoded, QString *customText = nullptr);
    static QString statusLabel(const QString &encoded);
    static QString statusColorFor(const QString &encoded);

    QString m_peerId;
    QString m_userName;
    bool m_firstLaunch = false;
    QString m_statusKind = QStringLiteral("online");
    QString m_statusText;
    bool m_online = false;
    qint64 m_onlineSince = 0;
    int m_revision = 0;

    QHash<QString, QList<ChatMessage> > m_messages;   // convId -> messages
    QHash<QString, qint64> m_created;                 // convId -> creation time (sorting empty ones)
    QHash<QString, QString> m_knownNames;
    QHash<QString, int> m_readCounts;
    QSet<QString> m_muted;
    QSet<QString> m_blocked;

    QHash<QString, Peer> m_peers;                     // discovered, not blocked
    QHash<QString, QString> m_tcpStatuses;            // presence received over TCP wins over TXT

    Mdns *m_mdns = nullptr;
    QTcpServer *m_server = nullptr;
    QHash<QString, QTcpSocket *> m_connections;       // peerId -> socket
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QHash<QTcpSocket *, QList<QByteArray> > m_pending; // queued until connected

    QHash<QString, QByteArray> m_incomingFiles;       // fileId -> data so far
    QHash<QString, QString> m_incomingFileConv;       // fileId -> convId

    QString m_current;
    MessageModel *m_model = nullptr;
    QTimer *m_saveTimer = nullptr;
};

#endif // CHATMANAGER_H
