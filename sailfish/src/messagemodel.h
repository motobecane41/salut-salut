#ifndef MESSAGEMODEL_H
#define MESSAGEMODEL_H

#include <QAbstractListModel>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>

struct FileTransferData
{
    QString id;
    QString fileName;
    qint64 fileSize = 0;
    QString localPath;
    double progress = 0;
};

struct ChatMessage
{
    QString id;
    QString senderName;
    QString senderPeerId;
    QString content;
    qint64 timestamp = 0;   // ms since Unix epoch
    bool fromMe = false;
    bool system = false;
    bool hasFile = false;
    FileTransferData file;
    QSet<QString> deliveredTo;
    QSet<QString> sentTo;

    QJsonObject toJson() const;
    static ChatMessage fromJson(const QJsonObject &o);
};

// Messages of the conversation shown in ChatPage. ChatManager pushes the full list
// with sync(); appends become row inserts so the view keeps its scroll position.
class MessageModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    enum Roles {
        MessageIdRole = Qt::UserRole + 1,
        SenderNameRole,
        ContentRole,
        TimestampRole,
        FromMeRole,
        SystemRole,
        IsFileRole,
        FileNameRole,
        FileSizeRole,
        FilePathRole,
        ProgressRole,
        DeliveryRole,
        ShowSenderRole,
    };

    explicit MessageModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void sync(const QList<ChatMessage> &messages, bool isGroup);

signals:
    void countChanged();

private:
    QList<ChatMessage> m_messages;
    bool m_isGroup = false;
};

QString formatFileSize(qint64 size);

#endif // MESSAGEMODEL_H
