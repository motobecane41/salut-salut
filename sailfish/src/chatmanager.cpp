#include "chatmanager.h"
#include "mdns.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <algorithm>

namespace {
const QString SERVICE_TYPE = QStringLiteral("_salut._tcp");

// Swift's default JSONEncoder encodes Date as seconds since 2001-01-01T00:00:00Z
const double SWIFT_REFERENCE_OFFSET = 978307200.0;

// Raw bytes per fileData chunk. A multiple of 3, so every chunk is standalone base64
// with no padding: the Swift app decodes each chunk on its own, the Python app
// concatenates the base64 strings before decoding — both work.
const int FILE_CHUNK = 24576;

// Arrivals seen during this window after going online are our own discovery of peers
// that were already there, not peers coming back: no "is back" message for them.
const qint64 ARRIVAL_QUIET_MS = 10000;

// A peer back this soon after leaving only had a Wi-Fi blip or a sleeping phone:
// neither "has left" nor "is back" stays in the conversation.
const qint64 PRESENCE_BLIP_MS = 120000;

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
}

ChatManager::ChatManager(const QString &overrideName, const QString &overrideId, QObject *parent)
    : QObject(parent), m_model(new MessageModel(this))
{
    QDir().mkpath(dataDir());
    loadIdentity(overrideName, overrideId);
    loadHistory();

    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(500);
    connect(m_saveTimer, &QTimer::timeout, this, &ChatManager::saveHistory);
    collapsePresenceRuns();   // after m_saveTimer: it schedules a save

    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState) {
        if (appActive() && !m_current.isEmpty())
            markRead(m_current);
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() {
        goOffline();
        saveHistory();
    });
}

ChatManager::~ChatManager()
{
    saveHistory();
}

// ================================================================ identity / persistence

QString ChatManager::dataDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

QString ChatManager::historyPath() const
{
    return dataDir() + QStringLiteral("/history-") + m_peerId + QStringLiteral(".json");
}

QString ChatManager::downloadsPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
}

void ChatManager::loadIdentity(const QString &overrideName, const QString &overrideId)
{
    if (!overrideId.isEmpty()) {
        m_peerId = overrideId;
        m_userName = overrideName.isEmpty() ? QStringLiteral("Sailfish") : overrideName;
        return;
    }
    QFile f(dataDir() + QStringLiteral("/identity.json"));
    if (f.open(QIODevice::ReadOnly)) {
        QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        m_peerId = o.value("peerID").toString();
        m_userName = o.value("displayName").toString();
    }
    if (m_peerId.isEmpty()) {
        m_peerId = newUuid();
        m_firstLaunch = true;
    }
    if (m_userName.isEmpty())
        m_userName = QStringLiteral("Sailfish");
    if (!overrideName.isEmpty())
        m_userName = overrideName;
    saveIdentity();
}

void ChatManager::saveIdentity()
{
    QJsonObject o;
    o["peerID"] = m_peerId;
    o["displayName"] = m_userName;
    QSaveFile f(dataDir() + QStringLiteral("/identity.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void ChatManager::loadHistory()
{
    QFile f(historyPath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    QJsonObject msgs = root.value("messages").toObject();
    for (auto it = msgs.constBegin(); it != msgs.constEnd(); ++it) {
        QList<ChatMessage> list;
        for (const QJsonValue &v : it.value().toArray())
            list << ChatMessage::fromJson(v.toObject());
        m_messages.insert(it.key(), list);
    }
    QJsonObject names = root.value("knownNames").toObject();
    for (auto it = names.constBegin(); it != names.constEnd(); ++it)
        m_knownNames.insert(it.key(), it.value().toString());
    QJsonObject reads = root.value("readCounts").toObject();
    for (auto it = reads.constBegin(); it != reads.constEnd(); ++it)
        m_readCounts.insert(it.key(), it.value().toInt());
    for (const QJsonValue &v : root.value("mutedConversationIDs").toArray())
        m_muted.insert(v.toString());
    for (const QJsonValue &v : root.value("blockedPeerIDs").toArray())
        m_blocked.insert(v.toString());
    QJsonObject created = root.value("created").toObject();
    for (auto it = created.constBegin(); it != created.constEnd(); ++it)
        m_created.insert(it.key(), qint64(it.value().toDouble()));
}

void ChatManager::scheduleSave()
{
    m_saveTimer->start();
}

void ChatManager::saveHistory()
{
    if (m_saveTimer)
        m_saveTimer->stop();
    QJsonObject msgs;
    for (auto it = m_messages.constBegin(); it != m_messages.constEnd(); ++it) {
        QJsonArray arr;
        for (const ChatMessage &m : it.value())
            arr.append(m.toJson());
        msgs.insert(it.key(), arr);
    }
    QJsonObject names, reads, created;
    for (auto it = m_knownNames.constBegin(); it != m_knownNames.constEnd(); ++it)
        names.insert(it.key(), it.value());
    for (auto it = m_readCounts.constBegin(); it != m_readCounts.constEnd(); ++it)
        reads.insert(it.key(), it.value());
    for (auto it = m_created.constBegin(); it != m_created.constEnd(); ++it)
        created.insert(it.key(), double(it.value()));
    QStringList muted = m_muted.toList(), blocked = m_blocked.toList();
    muted.sort();
    blocked.sort();

    QJsonObject root;
    root["messages"] = msgs;
    root["knownNames"] = names;
    root["readCounts"] = reads;
    root["mutedConversationIDs"] = QJsonArray::fromStringList(muted);
    root["blockedPeerIDs"] = QJsonArray::fromStringList(blocked);
    root["created"] = created;

    QSaveFile f(historyPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        if (!f.commit())
            qWarning() << "Salut: history save failed" << f.errorString();
    }
}

// ================================================================ status

QString ChatManager::decodeStatusKind(const QString &encoded, QString *customText)
{
    if (encoded.startsWith(QLatin1String("custom:"))) {
        if (customText)
            *customText = encoded.mid(7);
        return QStringLiteral("custom");
    }
    // "offline": legacy value broadcast by Swift builds < 1.2
    if (encoded == QLatin1String("unavailable") || encoded == QLatin1String("offline"))
        return QStringLiteral("unavailable");
    return QStringLiteral("online");
}

QString ChatManager::statusLabel(const QString &encoded)
{
    QString text;
    QString kind = decodeStatusKind(encoded, &text);
    if (kind == QLatin1String("custom"))
        return text;
    if (kind == QLatin1String("unavailable"))
        return tr("Unavailable");
    return tr("Online");
}

QString ChatManager::statusColorFor(const QString &encoded)
{
    QString kind = decodeStatusKind(encoded);
    if (kind == QLatin1String("custom"))
        return QStringLiteral("#FF9500");
    if (kind == QLatin1String("unavailable"))
        return QStringLiteral("#FF3B30");
    return QStringLiteral("#34C759");
}

static QString encodeStatus(const QString &kind, const QString &text)
{
    return kind == QLatin1String("custom") ? QStringLiteral("custom:") + text : kind;
}

QString ChatManager::statusDisplay() const
{
    return statusLabel(encodeStatus(m_statusKind, m_statusText));
}

QString ChatManager::statusColor() const
{
    return statusColorFor(encodeStatus(m_statusKind, m_statusText));
}

void ChatManager::setStatus(const QString &kind, const QString &customText)
{
    QString k = kind;
    if (k != QLatin1String("unavailable") && k != QLatin1String("custom"))
        k = QStringLiteral("online");
    if (k == QLatin1String("custom") && customText.trimmed().isEmpty())
        k = QStringLiteral("online");
    m_statusKind = k;
    m_statusText = k == QLatin1String("custom") ? customText.trimmed() : QString();
    emit profileChanged();
    broadcastPresence();
    if (m_mdns)
        m_mdns->updateTxt(txtRecord());
    // No status takes us offline: "Unavailable" stays reachable and visible
    if (!m_online)
        goOnline();
}

void ChatManager::setUserName(const QString &name)
{
    QString n = name.trimmed();
    n.replace(QLatin1Char('|'), QLatin1Char(' '));   // '|' separates peerID and name on the wire
    if (n.isEmpty() || n == m_userName)
        return;
    m_userName = n;
    saveIdentity();
    emit profileChanged();
    if (m_mdns) {
        // The display name is part of the service instance name, as in the Swift app
        m_mdns->updateTxt(txtRecord());
        m_mdns->rename(instanceLabel());
    }
}

// ================================================================ online / discovery

QMap<QString, QString> ChatManager::txtRecord() const
{
    QMap<QString, QString> txt;
    txt.insert(QStringLiteral("peerID"), m_peerId);
    txt.insert(QStringLiteral("displayName"), m_userName);
    txt.insert(QStringLiteral("status"), encodeStatus(m_statusKind, m_statusText));
    return txt;
}

QString ChatManager::instanceLabel() const
{
    // Single DNS label, 63 bytes max: trim the name (never the peerID), on a UTF-8 boundary
    QString label = m_peerId + QLatin1Char('|') + m_userName;
    while (label.toUtf8().size() > 63)
        label.chop(1);
    return label;
}

void ChatManager::goOnline()
{
    if (m_online)
        return;
    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::AnyIPv4, 0)) {
        qWarning() << "Salut: TCP listen failed" << m_server->errorString();
        delete m_server;
        m_server = nullptr;
        return;
    }
    connect(m_server, &QTcpServer::newConnection, this, &ChatManager::onNewConnection);

    QString hostLabel = QStringLiteral("salut-") + m_peerId.left(8).toLower();
    m_mdns = new Mdns(SERVICE_TYPE, hostLabel, this);
    connect(m_mdns, &Mdns::servicesChanged, this, &ChatManager::onServicesChanged);
    if (!m_mdns->start())
        qWarning() << "Salut: mDNS unavailable, peers will not be discovered";
    m_mdns->publish(instanceLabel(), m_server->serverPort(), txtRecord());
    qDebug() << "Salut: online on port" << m_server->serverPort() << "as" << m_userName;

    m_online = true;
    m_onlineSince = nowMs();
    emit onlineChanged();
}

void ChatManager::goOffline()
{
    if (!m_online)
        return;
    for (QTcpSocket *s : m_connections.values())
        s->abort();
    for (QTcpSocket *s : m_buffers.keys())
        s->abort();
    m_connections.clear();
    m_buffers.clear();
    m_pending.clear();
    if (m_mdns) {
        m_mdns->stop();   // sends goodbye packets
        delete m_mdns;
        m_mdns = nullptr;
    }
    delete m_server;
    m_server = nullptr;
    m_peers.clear();
    m_tcpStatuses.clear();
    m_online = false;
    emit onlineChanged();
    conversationsTouched();
}

void ChatManager::onServicesChanged()
{
    QHash<QString, Peer> found;
    for (const MdnsService &s : m_mdns->services()) {
        int bar = s.instance.indexOf(QLatin1Char('|'));
        Peer p;
        p.id = s.txt.value(QStringLiteral("peerID"), bar > 0 ? s.instance.left(bar) : s.instance);
        p.name = s.txt.value(QStringLiteral("displayName"));
        if (p.name.isEmpty())
            p.name = bar > 0 ? s.instance.mid(bar + 1) : s.instance;
        p.status = s.txt.value(QStringLiteral("status"), QStringLiteral("online"));
        p.host = s.address;
        p.port = s.port;
        if (p.id.isEmpty() || p.id == m_peerId)
            continue;
        m_knownNames.insert(p.id, p.name);
        if (m_blocked.contains(p.id))
            continue;
        if (m_tcpStatuses.contains(p.id))
            p.status = m_tcpStatuses.value(p.id);
        found.insert(p.id, p);
    }

    const QSet<QString> before = m_peers.keys().toSet();
    const QSet<QString> after = found.keys().toSet();

    for (const QString &id : before - after) {
        if (QTcpSocket *s = m_connections.take(id))
            s->abort();
        m_tcpStatuses.remove(id);
        appendPresenceMessage(id, tr("%1 has left Salut Salut").arg(nameFor(id)), false);
    }

    // A peer whose address or port changed (app restarted) needs a fresh connection
    for (const QString &id : before & after) {
        const Peer &o = m_peers[id], &n = found[id];
        if (o.host != n.host || o.port != n.port) {
            if (QTcpSocket *s = m_connections.take(id))
                s->abort();
        }
    }

    m_peers = found;

    bool quiet = nowMs() - m_onlineSince < ARRIVAL_QUIET_MS;
    for (const QString &id : after - before) {
        bool hasConversation = false;
        for (const QString &convId : m_messages.keys())
            hasConversation |= convId.split(QLatin1Char(':')).contains(id);
        if (!hasConversation)
            continue;
        connectToPeer(id);
        if (!quiet)
            appendPresenceMessage(id, tr("%1 is back").arg(nameFor(id)), true);
    }

    conversationsTouched();
}

// ================================================================ connections

void ChatManager::onNewConnection()
{
    while (QTcpSocket *s = m_server->nextPendingConnection())
        setupSocket(s);
}

void ChatManager::setupSocket(QTcpSocket *socket)
{
    m_buffers.insert(socket, QByteArray());
    connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { onReadyRead(socket); });
    connect(socket, &QTcpSocket::connected, this, [this, socket]() {
        for (const QByteArray &line : m_pending.take(socket))
            socket->write(line);
    });
    connect(socket, &QTcpSocket::disconnected, this, [this, socket]() { onSocketGone(socket); });
    connect(socket, static_cast<void (QAbstractSocket::*)(QAbstractSocket::SocketError)>(&QAbstractSocket::error),
            this, [this, socket](QAbstractSocket::SocketError) { onSocketGone(socket); });
}

void ChatManager::onSocketGone(QTcpSocket *socket)
{
    if (!m_buffers.contains(socket))
        return;   // already handled (error + disconnected both fire)
    m_buffers.remove(socket);
    m_pending.remove(socket);
    for (auto it = m_connections.begin(); it != m_connections.end();) {
        if (it.value() == socket)
            it = m_connections.erase(it);
        else
            ++it;
    }
    socket->deleteLater();
}

void ChatManager::connectToPeer(const QString &peerId)
{
    if (m_blocked.contains(peerId) || m_connections.contains(peerId) || !m_peers.contains(peerId))
        return;
    const Peer &p = m_peers[peerId];
    QTcpSocket *s = new QTcpSocket(this);
    setupSocket(s);
    m_connections.insert(peerId, s);
    s->connectToHost(p.host, p.port);
}

bool ChatManager::sendTo(const QString &peerId, const QByteArray &line)
{
    connectToPeer(peerId);
    QTcpSocket *s = m_connections.value(peerId);
    if (!s)
        return false;
    if (s->state() == QAbstractSocket::ConnectedState)
        s->write(line);
    else
        m_pending[s].append(line);
    return true;
}

QByteArray ChatManager::wire(const QString &type, const QStringList &recipients, const QString &content,
                             const QJsonValue &fileInfo, const QString &messageId) const
{
    QJsonObject o;
    o["type"] = type;
    o["senderName"] = m_userName;
    o["senderPeerID"] = m_peerId;
    o["recipientPeerIDs"] = QJsonArray::fromStringList(recipients);
    o["content"] = content;
    o["timestamp"] = nowMs() / 1000.0 - SWIFT_REFERENCE_OFFSET;
    o["fileInfo"] = fileInfo.isUndefined() ? QJsonValue(QJsonValue::Null) : fileInfo;
    o["messageID"] = messageId.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(messageId);
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}

void ChatManager::broadcastPresence()
{
    QByteArray line = wire(QStringLiteral("presence"), QStringList(), encodeStatus(m_statusKind, m_statusText));
    for (QTcpSocket *s : m_connections.values()) {
        if (s->state() == QAbstractSocket::ConnectedState)
            s->write(line);
    }
}

// ================================================================ conversations

QString ChatManager::newUuid()
{
    // Same shape as Swift's UUID().uuidString
    return QUuid::createUuid().toString().mid(1, 36).toUpper();
}

QString ChatManager::conversationId(QSet<QString> participants)
{
    participants.remove(QString());
    QStringList ids = participants.toList();
    ids.sort();
    return ids.join(QLatin1Char(':'));
}

QStringList ChatManager::otherParticipants(const QString &convId) const
{
    QStringList ids = convId.split(QLatin1Char(':'), QString::SkipEmptyParts);
    ids.removeAll(m_peerId);
    return ids;
}

QString ChatManager::nameFor(const QString &peerId) const
{
    if (m_peers.contains(peerId))
        return m_peers[peerId].name;
    return m_knownNames.value(peerId, tr("Unknown"));
}

QString ChatManager::displayName(const QString &convId) const
{
    QStringList names;
    for (const QString &id : otherParticipants(convId))
        names << nameFor(id);
    names.sort(Qt::CaseInsensitive);
    return names.join(QStringLiteral(", "));
}

QVariantMap ChatManager::statusFor(const QString &convId) const
{
    QStringList others = otherParticipants(convId);
    QVariantMap s;
    if (others.size() > 1) {
        int online = 0;
        for (const QString &id : others)
            online += m_peers.contains(id) ? 1 : 0;
        s["text"] = tr("%1/%2 online").arg(online).arg(others.size());
        s["color"] = online > 0 ? QStringLiteral("#34C759") : QStringLiteral("#8E8E93");
        s["canSend"] = true;
        s["online"] = online > 0;
        return s;
    }
    QString id = others.value(0);
    if (!m_peers.contains(id)) {
        s["text"] = tr("Offline");
        s["color"] = QStringLiteral("#FF3B30");
        s["canSend"] = false;
        s["online"] = false;
        return s;
    }
    QString status = m_peers[id].status;
    s["text"] = statusLabel(status);
    s["color"] = statusColorFor(status);
    // Only a 1-1 chat whose single recipient declared themselves unavailable is blocked
    s["canSend"] = decodeStatusKind(status) != QLatin1String("unavailable");
    s["online"] = true;
    return s;
}

int ChatManager::unreadCount(const QString &convId) const
{
    return qMax(0, m_messages.value(convId).size() - m_readCounts.value(convId, 0));
}

int ChatManager::totalUnread() const
{
    int total = 0;
    for (const QString &id : m_messages.keys()) {
        if (!m_muted.contains(id))
            total += unreadCount(id);
    }
    return total;
}

QVariantMap ChatManager::conversationInfo(const QString &convId) const
{
    QVariantMap m = statusFor(convId);
    const QList<ChatMessage> &msgs = m_messages[convId];
    QStringList others = otherParticipants(convId);
    QStringList members;
    for (const QString &id : others)
        members << nameFor(id);
    members.sort(Qt::CaseInsensitive);

    m["convId"] = convId;
    m["title"] = displayName(convId);
    m["isGroup"] = others.size() > 1;
    m["members"] = members;
    m["muted"] = m_muted.contains(convId);
    m["unread"] = unreadCount(convId);
    m["exists"] = m_messages.contains(convId);
    m["peerId"] = others.size() == 1 ? others.first() : QString();
    QString last;
    qint64 lastTime = m_created.value(convId, 0);
    for (int i = msgs.size() - 1; i >= 0; --i) {
        const ChatMessage &msg = msgs.at(i);
        if (msg.system)
            continue;
        last = msg.hasFile ? QStringLiteral("📎 ") + msg.file.fileName : msg.content;
        if (others.size() > 1 && !msg.fromMe)
            last = msg.senderName + QStringLiteral(": ") + last;
        break;
    }
    if (!msgs.isEmpty())
        lastTime = msgs.last().timestamp;
    m["lastText"] = last;
    m["lastTime"] = lastTime > 0 ? QDateTime::fromMSecsSinceEpoch(lastTime) : QDateTime();
    m["sortKey"] = double(lastTime);
    return m;
}

QVariantList ChatManager::conversations() const
{
    QList<QVariantMap> list;
    for (const QString &id : m_messages.keys())
        list << conversationInfo(id);
    std::sort(list.begin(), list.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value("sortKey").toDouble() > b.value("sortKey").toDouble();
    });
    QVariantList result;
    for (const QVariantMap &m : list)
        result << m;
    return result;
}

QVariantList ChatManager::peers() const
{
    QList<Peer> list = m_peers.values();
    std::sort(list.begin(), list.end(), [](const Peer &a, const Peer &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    QVariantList result;
    for (const Peer &p : list) {
        QVariantMap m;
        m["peerId"] = p.id;
        m["name"] = p.name;
        m["statusKind"] = decodeStatusKind(p.status);
        m["statusText"] = statusLabel(p.status);
        m["statusColor"] = statusColorFor(p.status);
        result << m;
    }
    return result;
}

QVariantList ChatManager::blockedPeers() const
{
    QVariantList result;
    for (const QString &id : m_blocked) {
        QVariantMap m;
        m["peerId"] = id;
        m["name"] = m_knownNames.value(id, tr("Unknown"));
        result << m;
    }
    return result;
}

QString ChatManager::conversationWithPeer(const QString &peerId)
{
    QSet<QString> ids;
    ids << m_peerId << peerId;
    QString convId = conversationId(ids);
    if (!m_messages.contains(convId)) {
        m_messages.insert(convId, QList<ChatMessage>());
        m_readCounts.insert(convId, 0);
        m_created.insert(convId, nowMs());
        scheduleSave();
        conversationsTouched();
    }
    connectToPeer(peerId);
    return convId;
}

QString ChatManager::createGroup(const QStringList &peerIds)
{
    if (peerIds.size() == 1)
        return conversationWithPeer(peerIds.first());
    QSet<QString> ids = peerIds.toSet();
    ids << m_peerId;
    QString convId = conversationId(ids);
    if (!m_messages.contains(convId)) {
        m_messages.insert(convId, QList<ChatMessage>());
        m_readCounts.insert(convId, 0);
        m_created.insert(convId, nowMs());
        scheduleSave();
        conversationsTouched();
    }
    for (const QString &id : peerIds)
        connectToPeer(id);
    return convId;
}

void ChatManager::setCurrentConversation(const QString &convId)
{
    if (convId == m_current)
        return;
    m_current = convId;
    m_model->sync(m_messages.value(convId), otherParticipants(convId).size() > 1);
    if (!convId.isEmpty())
        markRead(convId);
    emit currentConversationChanged();
}

void ChatManager::markRead(const QString &convId)
{
    int n = m_messages.value(convId).size();
    if (m_readCounts.value(convId, -1) != n) {
        m_readCounts.insert(convId, n);
        scheduleSave();
        conversationsTouched();
    }
}

bool ChatManager::appActive() const
{
    return qGuiApp->applicationState() == Qt::ApplicationActive;
}

void ChatManager::conversationsTouched(const QString &convId)
{
    if (!m_current.isEmpty() && (convId.isEmpty() || convId == m_current))
        m_model->sync(m_messages.value(m_current), otherParticipants(m_current).size() > 1);
    ++m_revision;
    emit modelChanged();
}

void ChatManager::appendMessage(const QString &convId, const ChatMessage &m)
{
    if (!m_messages.contains(convId))
        m_created.insert(convId, nowMs());
    m_messages[convId].append(m);
    if (m.fromMe || m.system || (convId == m_current && appActive()))
        m_readCounts[convId] = m_readCounts.value(convId, 0) + 1;
    scheduleSave();
    conversationsTouched(convId);
}

// Presence messages ("has left", "is back") of one peer do not pile up: a new one
// replaces the previous one when nothing was said in between, and a return within
// PRESENCE_BLIP_MS of leaving removes the "has left" without adding anything.
void ChatManager::appendPresenceMessage(const QString &peerId, const QString &text, bool back)
{
    const qint64 now = nowMs();
    for (const QString &convId : m_messages.keys()) {
        if (!convId.split(QLatin1Char(':')).contains(peerId))
            continue;
        QList<ChatMessage> &list = m_messages[convId];
        if (!list.isEmpty() && list.last().system && list.last().senderPeerId == peerId) {
            const bool blip = back && now - list.last().timestamp < PRESENCE_BLIP_MS;
            list.removeLast();
            if (m_readCounts.value(convId, 0) > list.size())
                m_readCounts.insert(convId, list.size());
            if (blip) {
                scheduleSave();
                conversationsTouched(convId);
                continue;
            }
        }
        ChatMessage m;
        m.id = newUuid();
        m.senderPeerId = peerId;
        m.content = text;
        m.timestamp = now;
        m.system = true;
        appendMessage(convId, m);
    }
}

// History saved before presence messages were collapsed: keep only the last of
// each run of consecutive system messages.
void ChatManager::collapsePresenceRuns()
{
    for (auto it = m_messages.begin(); it != m_messages.end(); ++it) {
        QList<ChatMessage> &list = it.value();
        int read = m_readCounts.value(it.key(), 0);
        bool changed = false;
        for (int i = list.size() - 2; i >= 0; --i) {
            if (list.at(i).system && list.at(i + 1).system) {
                list.removeAt(i);
                if (i < read)
                    --read;
                changed = true;
            }
        }
        if (changed) {
            m_readCounts.insert(it.key(), qMax(0, read));
            scheduleSave();
        }
    }
}

void ChatManager::toggleMute(const QString &convId)
{
    if (m_muted.contains(convId))
        m_muted.remove(convId);
    else
        m_muted.insert(convId);
    scheduleSave();
    conversationsTouched();
}

void ChatManager::deleteConversation(const QString &convId)
{
    m_messages.remove(convId);
    m_readCounts.remove(convId);
    m_created.remove(convId);
    m_muted.remove(convId);
    if (m_current == convId)
        setCurrentConversation(QString());
    scheduleSave();
    conversationsTouched();
}

void ChatManager::blockPeer(const QString &peerId)
{
    m_blocked.insert(peerId);
    if (QTcpSocket *s = m_connections.take(peerId))
        s->abort();
    m_peers.remove(peerId);
    m_tcpStatuses.remove(peerId);
    scheduleSave();
    conversationsTouched();
}

void ChatManager::unblockPeer(const QString &peerId)
{
    m_blocked.remove(peerId);
    scheduleSave();
    if (m_mdns)
        onServicesChanged();
    conversationsTouched();
}

void ChatManager::maybeNotify(const QString &convId, const QString &title, const QString &body)
{
    if (m_muted.contains(convId))
        return;
    // In a group, an unavailable member still receives messages but is not disturbed
    if (otherParticipants(convId).size() > 1 && m_statusKind == QLatin1String("unavailable"))
        return;
    if (appActive() && convId == m_current)
        return;
    emit notificationRequested(title, body, convId);
}

// ================================================================ sending

void ChatManager::sendMessage(const QString &text)
{
    QString content = text.trimmed();
    if (content.isEmpty() || m_current.isEmpty())
        return;
    const QString convId = m_current;
    const QStringList recipients = otherParticipants(convId);
    const QString messageId = newUuid();
    const QByteArray line = wire(QStringLiteral("chat"), recipients, content, QJsonValue(), messageId);

    ChatMessage m;
    m.id = messageId;
    m.senderName = m_userName;
    m.senderPeerId = m_peerId;
    m.content = content;
    m.timestamp = nowMs();
    m.fromMe = true;
    for (const QString &id : recipients) {
        if (m_peers.contains(id) && sendTo(id, line))
            m.sentTo.insert(id);
    }
    appendMessage(convId, m);
}

bool ChatManager::sendFile(const QString &path)
{
    if (m_current.isEmpty())
        return false;
    QString localPath = path;
    if (localPath.startsWith(QLatin1String("file://")))
        localPath = QUrl(localPath).toLocalFile();
    QFile f(localPath);
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "Salut: cannot read" << localPath << f.errorString();
        return false;
    }
    const QByteArray data = f.readAll();
    const QString convId = m_current;
    const QStringList recipients = otherParticipants(convId);
    const QString fileId = newUuid();
    const QString fileName = QFileInfo(localPath).fileName();
    const int totalChunks = (data.size() + FILE_CHUNK - 1) / FILE_CHUNK;

    ChatMessage m;
    m.id = newUuid();
    m.senderName = m_userName;
    m.senderPeerId = m_peerId;
    m.content = tr("Sending %1").arg(fileName);
    m.timestamp = nowMs();
    m.fromMe = true;
    m.hasFile = true;
    m.file.id = fileId;
    m.file.fileName = fileName;
    m.file.fileSize = data.size();
    m.file.localPath = localPath;
    m.file.progress = 1.0;

    for (const QString &id : recipients) {
        if (!m_peers.contains(id))
            continue;
        for (int i = 0; i < totalChunks; ++i) {
            QJsonObject info;
            info["id"] = fileId;
            info["fileName"] = fileName;
            info["fileSize"] = double(data.size());
            info["chunkIndex"] = i;
            info["totalChunks"] = totalChunks;
            info["data"] = QString::fromLatin1(data.mid(i * FILE_CHUNK, FILE_CHUNK).toBase64());
            sendTo(id, wire(QStringLiteral("fileData"), recipients, QString(), info));
        }
        QJsonObject done;
        done["id"] = fileId;
        done["fileName"] = fileName;
        done["fileSize"] = double(data.size());
        done["chunkIndex"] = QJsonValue(QJsonValue::Null);
        done["totalChunks"] = QJsonValue(QJsonValue::Null);
        done["data"] = QJsonValue(QJsonValue::Null);
        sendTo(id, wire(QStringLiteral("fileComplete"), recipients, fileName, done));
        m.sentTo.insert(id);
    }
    appendMessage(convId, m);
    return true;
}

// ================================================================ receiving

void ChatManager::onReadyRead(QTcpSocket *socket)
{
    if (!m_buffers.contains(socket))
        return;
    // Work on a copy: handling a message may add sockets to m_buffers and rehash it
    QByteArray buf = m_buffers.value(socket) + socket->readAll();
    QList<QByteArray> lines;
    int nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
        lines << buf.left(nl);
        buf.remove(0, nl + 1);
    }
    m_buffers.insert(socket, buf);

    for (const QByteArray &line : lines) {
        if (line.trimmed().isEmpty())
            continue;
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            continue;
        handleWire(doc.object(), socket);
        if (!m_buffers.contains(socket))
            return;   // socket dropped while handling (e.g. sender blocked)
    }
}

void ChatManager::handleWire(const QJsonObject &msg, QTcpSocket *socket)
{
    const QString type = msg.value("type").toString();
    const QString sender = msg.value("senderPeerID").toString();
    const QString senderName = msg.value("senderName").toString();

    // A blocked peer stays ignored even over a connection that is still open
    if (m_blocked.contains(sender))
        return;

    if (!sender.isEmpty()) {
        m_knownNames.insert(sender, senderName);
        // Keep the inbound connection, so presence flows both ways
        if (!m_connections.contains(sender))
            m_connections.insert(sender, socket);
    }

    QSet<QString> participants;
    for (const QJsonValue &v : msg.value("recipientPeerIDs").toArray())
        participants.insert(v.toString());
    participants << sender << m_peerId;
    participants.remove(QString());
    if (participants.size() < 2) {
        // Legacy peers without peerIDs: fall back on the sender name
        QString fallback = senderName;
        for (auto it = m_knownNames.constBegin(); it != m_knownNames.constEnd(); ++it) {
            if (it.value() == senderName) {
                fallback = it.key();
                break;
            }
        }
        participants << fallback;
    }
    const QString convId = conversationId(participants);

    double ts = msg.value("timestamp").toDouble(-1);
    qint64 timestamp = ts >= 0 ? qint64((ts + SWIFT_REFERENCE_OFFSET) * 1000) : nowMs();

    if (type == QLatin1String("chat")) {
        QString messageId = msg.value("messageID").toString();
        ChatMessage m;
        m.id = messageId.isEmpty() ? newUuid() : messageId.toUpper();
        m.senderName = senderName;
        m.senderPeerId = sender;
        m.content = msg.value("content").toString();
        m.timestamp = timestamp;
        appendMessage(convId, m);

        bool group = otherParticipants(convId).size() > 1;
        maybeNotify(convId, group ? displayName(convId) : senderName,
                    group ? senderName + QStringLiteral(": ") + m.content : m.content);

        if (!messageId.isEmpty() && socket->state() == QAbstractSocket::ConnectedState) {
            // Swift reads the id from messageID, the Python app from content: send both
            socket->write(wire(QStringLiteral("ack"), QStringList(), messageId, QJsonValue(), messageId));
        }
    } else if (type == QLatin1String("ack")) {
        QString id = msg.value("messageID").toString();
        if (id.isEmpty())
            id = msg.value("content").toString();
        handleAck(id, sender);
    } else if (type == QLatin1String("presence")) {
        QString status = msg.value("content").toString();
        m_tcpStatuses.insert(sender, status);
        if (m_peers.contains(sender))
            m_peers[sender].status = status;
        conversationsTouched();
    } else if (type == QLatin1String("fileData")) {
        handleFileData(msg, msg.value("fileInfo").toObject(), convId);
    } else if (type == QLatin1String("fileComplete")) {
        handleFileComplete(msg, msg.value("fileInfo").toObject(), convId);
    }
    // fileOffer / fileAccept: declared by the protocol, unused by every client
}

void ChatManager::handleAck(const QString &messageId, const QString &fromPeer)
{
    if (messageId.isEmpty())
        return;
    const QString id = messageId.toUpper();
    for (auto it = m_messages.begin(); it != m_messages.end(); ++it) {
        for (ChatMessage &m : it.value()) {
            if (m.id.toUpper() == id) {
                m.deliveredTo.insert(fromPeer);
                scheduleSave();
                conversationsTouched(it.key());
                return;
            }
        }
    }
}

void ChatManager::handleFileData(const QJsonObject &msg, const QJsonObject &info, const QString &convId)
{
    const QString fileId = info.value("id").toString().toUpper();
    const QString data = info.value("data").toString();
    if (fileId.isEmpty() || data.isEmpty())
        return;

    if (!m_incomingFiles.contains(fileId)) {
        m_incomingFiles.insert(fileId, QByteArray());
        m_incomingFileConv.insert(fileId, convId);
        ChatMessage m;
        m.id = newUuid();
        m.senderName = msg.value("senderName").toString();
        m.senderPeerId = msg.value("senderPeerID").toString();
        m.content = tr("Receiving %1").arg(info.value("fileName").toString());
        m.timestamp = nowMs();
        m.hasFile = true;
        m.file.id = fileId;
        m.file.fileName = info.value("fileName").toString();
        m.file.fileSize = qint64(info.value("fileSize").toDouble());
        m.file.progress = 0;
        // Not counted as read until the file is there
        m_messages[convId].append(m);
    }
    m_incomingFiles[fileId].append(QByteArray::fromBase64(data.toLatin1()));

    int total = info.value("totalChunks").toInt(0);
    int index = info.value("chunkIndex").toInt(0);
    const QString targetConv = m_incomingFileConv.value(fileId);
    for (ChatMessage &m : m_messages[targetConv]) {
        if (m.hasFile && m.file.id == fileId) {
            m.file.progress = total > 0 ? double(index + 1) / total : 0.5;
            break;
        }
    }
    // Refresh the UI at most every 8 chunks (and on the last one)
    if (total <= 0 || index % 8 == 0 || index + 1 == total)
        conversationsTouched(targetConv);
}

void ChatManager::handleFileComplete(const QJsonObject &msg, const QJsonObject &info, const QString &convId)
{
    const QString fileId = info.value("id").toString().toUpper();
    if (!m_incomingFiles.contains(fileId))
        return;
    const QByteArray data = m_incomingFiles.take(fileId);
    // The Python app sends fileComplete to a single recipient: keep the chunks' conversation
    const QString targetConv = m_incomingFileConv.take(fileId);
    Q_UNUSED(convId);

    QString dir = downloadsPath();
    QDir().mkpath(dir);
    QString name = QFileInfo(info.value("fileName").toString()).fileName();   // no path tricks
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        name = QStringLiteral("salut-file");
    QFileInfo fi(name);
    QString base = fi.completeBaseName(), ext = fi.suffix();
    QString dest = dir + QLatin1Char('/') + name;
    for (int n = 1; QFile::exists(dest); ++n)
        dest = dir + QLatin1Char('/') + base + QStringLiteral(" (%1)").arg(n) + (ext.isEmpty() ? QString() : QLatin1Char('.') + ext);

    QFile out(dest);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size()) {
        qWarning() << "Salut: cannot save received file" << dest << out.errorString();
        return;
    }
    out.close();

    const QString sender = msg.value("senderName").toString();
    QList<ChatMessage> &list = m_messages[targetConv];
    for (int i = 0; i < list.size(); ++i) {
        ChatMessage &m = list[i];
        if (m.hasFile && m.file.id == fileId) {
            m.file.localPath = dest;
            m.file.progress = 1.0;
            m.file.fileSize = data.size();
            m.content = tr("File received: %1").arg(name);
            break;
        }
    }
    scheduleSave();
    conversationsTouched(targetConv);
    if (targetConv == m_current && appActive())
        markRead(targetConv);

    bool group = otherParticipants(targetConv).size() > 1;
    QString body = QStringLiteral("📎 ") + name;
    maybeNotify(targetConv, group ? displayName(targetConv) : sender,
                group ? sender + QStringLiteral(": ") + body : body);
}
