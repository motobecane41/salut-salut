#include "messagemodel.h"

#include <QCoreApplication>
#include <QLocale>

#include <QDateTime>
#include <QJsonArray>

static QJsonArray setToJson(const QSet<QString> &set)
{
    QStringList list = set.toList();
    list.sort();
    return QJsonArray::fromStringList(list);
}

static QSet<QString> setFromJson(const QJsonValue &v)
{
    QSet<QString> set;
    for (const QJsonValue &e : v.toArray())
        set.insert(e.toString());
    return set;
}

QJsonObject ChatMessage::toJson() const
{
    QJsonObject o;
    o["id"] = id;
    o["senderName"] = senderName;
    o["senderPeerID"] = senderPeerId;
    o["content"] = content;
    o["timestamp"] = double(timestamp);
    o["isFromMe"] = fromMe;
    o["isSystemMessage"] = system;
    if (hasFile) {
        QJsonObject f;
        f["id"] = file.id;
        f["fileName"] = file.fileName;
        f["fileSize"] = double(file.fileSize);
        f["localPath"] = file.localPath;
        f["progress"] = file.progress;
        o["fileTransfer"] = f;
    }
    o["deliveredTo"] = setToJson(deliveredTo);
    o["sentTo"] = setToJson(sentTo);
    return o;
}

ChatMessage ChatMessage::fromJson(const QJsonObject &o)
{
    ChatMessage m;
    m.id = o.value("id").toString();
    m.senderName = o.value("senderName").toString();
    m.senderPeerId = o.value("senderPeerID").toString();
    m.content = o.value("content").toString();
    m.timestamp = qint64(o.value("timestamp").toDouble());
    m.fromMe = o.value("isFromMe").toBool();
    m.system = o.value("isSystemMessage").toBool();
    QJsonObject f = o.value("fileTransfer").toObject();
    if (!f.isEmpty()) {
        m.hasFile = true;
        m.file.id = f.value("id").toString();
        m.file.fileName = f.value("fileName").toString();
        m.file.fileSize = qint64(f.value("fileSize").toDouble());
        m.file.localPath = f.value("localPath").toString();
        m.file.progress = f.value("progress").toDouble();
    }
    m.deliveredTo = setFromJson(o.value("deliveredTo"));
    m.sentTo = setFromJson(o.value("sentTo"));
    return m;
}

QString formatFileSize(qint64 size)
{
    // units are translated (French: o, Ko, Mo, Go), numbers follow the locale
    const char *units[] = {QT_TRANSLATE_NOOP("MessageModel", "B"), QT_TRANSLATE_NOOP("MessageModel", "KB"),
                           QT_TRANSLATE_NOOP("MessageModel", "MB"), QT_TRANSLATE_NOOP("MessageModel", "GB")};
    double s = double(size);
    int u = 0;
    while (s >= 1024 && u < 3) {
        s /= 1024;
        ++u;
    }
    const QString unit = QCoreApplication::translate("MessageModel", units[u]);
    if (u == 0)
        return QLocale().toString(size) + QLatin1Char(' ') + unit;
    return QLocale().toString(s, 'f', 1) + QLatin1Char(' ') + unit;
}

MessageModel::MessageModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int MessageModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_messages.size();
}

QVariant MessageModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_messages.size())
        return QVariant();
    const ChatMessage &m = m_messages.at(index.row());
    switch (role) {
    case MessageIdRole: return m.id;
    case SenderNameRole: return m.senderName;
    case ContentRole: return m.content;
    case TimestampRole: return QDateTime::fromMSecsSinceEpoch(m.timestamp);
    case FromMeRole: return m.fromMe;
    case SystemRole: return m.system;
    case IsFileRole: return m.hasFile;
    case FileNameRole: return m.file.fileName;
    case FileSizeRole: return formatFileSize(m.file.fileSize);
    case FilePathRole: return m.file.localPath;
    case ProgressRole: return m.file.progress;
    case DeliveryRole: {
        // "", "sent" (✓) or "delivered" (✓✓ — every online recipient acknowledged)
        if (!m.fromMe || m.system || m.hasFile)
            return QString();
        if (m.sentTo.isEmpty())
            return QString();
        QSet<QString> pending = m.sentTo;
        pending.subtract(m.deliveredTo);
        return pending.isEmpty() ? QStringLiteral("delivered") : QStringLiteral("sent");
    }
    case ShowSenderRole:
        return m_isGroup && !m.fromMe && !m.system;
    }
    return QVariant();
}

QHash<int, QByteArray> MessageModel::roleNames() const
{
    QHash<int, QByteArray> r;
    r[MessageIdRole] = "messageId";
    r[SenderNameRole] = "senderName";
    r[ContentRole] = "content";
    r[TimestampRole] = "timestamp";
    r[FromMeRole] = "fromMe";
    r[SystemRole] = "system";
    r[IsFileRole] = "isFile";
    r[FileNameRole] = "fileName";
    r[FileSizeRole] = "fileSize";
    r[FilePathRole] = "filePath";
    r[ProgressRole] = "progress";
    r[DeliveryRole] = "delivery";
    r[ShowSenderRole] = "showSender";
    return r;
}

void MessageModel::sync(const QList<ChatMessage> &messages, bool isGroup)
{
    bool sameConversationShape = isGroup == m_isGroup;
    int old = m_messages.size();
    int added = messages.size() - old;
    bool prefixSame = sameConversationShape && added >= 0;
    for (int i = 0; prefixSame && i < old; ++i)
        prefixSame = messages.at(i).id == m_messages.at(i).id;

    if (!prefixSame) {
        beginResetModel();
        m_messages = messages;
        m_isGroup = isGroup;
        endResetModel();
        emit countChanged();
        return;
    }

    // Existing rows may have changed (progress, delivery, file received)
    if (added > 0) {
        beginInsertRows(QModelIndex(), old, old + added - 1);
        m_messages = messages;
        endInsertRows();
        emit countChanged();
    } else {
        m_messages = messages;
    }
    if (old > 0)
        emit dataChanged(index(0), index(old - 1));
}
