#ifndef MDNS_H
#define MDNS_H

// Minimal mDNS / DNS-SD responder + browser (RFC 6762 / 6763).
//
// Sailfish OS ships no Avahi daemon, so the app speaks the protocol itself over a
// multicast UDP socket. It is just enough to interoperate with Apple's Bonjour
// (NWListener / NWBrowser in the macOS / iOS app) and Python zeroconf (Linux app):
// publish one service instance (PTR + SRV + TXT + A) and browse one service type.

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QStringList>

class QTimer;
class QUdpSocket;

struct MdnsService
{
    QString instance;              // instance label, e.g. "peerID|Alice"
    QMap<QString, QString> txt;
    QHostAddress address;
    quint16 port = 0;
};

class Mdns : public QObject
{
    Q_OBJECT
public:
    explicit Mdns(const QString &serviceType, const QString &hostLabel, QObject *parent = nullptr);
    ~Mdns();

    bool start();
    void stop();

    // Publishing (one instance)
    void publish(const QString &instance, quint16 port, const QMap<QString, QString> &txt);
    void updateTxt(const QMap<QString, QString> &txt);
    void rename(const QString &instance);
    void unpublish();

    // Browsing: resolved instances of serviceType (with port and address known)
    QList<MdnsService> services() const;

signals:
    void servicesChanged();

private:
    typedef QList<QByteArray> Name;   // list of labels

    struct Record {
        Name name;
        quint16 type = 0;
        quint16 cls = 1;
        bool cacheFlush = false;
        quint32 ttl = 0;
        // decoded rdata
        Name target;                     // PTR, SRV
        quint16 port = 0;                // SRV
        QList<QByteArray> txt;           // TXT
        QHostAddress address;            // A
    };

    struct Instance {
        QString label;
        qint64 lastSeen = 0;
        qint64 expires = 0;
        bool hasSrv = false;
        quint16 port = 0;
        Name target;
        QMap<QString, QString> txt;
    };

    void readPending();
    void handlePacket(const QByteArray &pkt, const QHostAddress &from, quint16 fromPort);
    void handleQuery(const QByteArray &pkt, const QList<QPair<Name, quint16> > &questions,
                     quint16 id, const QHostAddress &from, quint16 fromPort);
    void handleRecords(const QList<Record> &records);
    void tick();
    void sendBrowseQuery();
    void resolveMissing();
    void announce(quint32 ttlScale);
    void refreshInterfaces();
    void sendPacket(const QByteArray &pkt);

    QList<Record> ownRecords(quint32 ttlScale) const;
    QList<QHostAddress> localAddresses() const;
    Name serviceName() const;
    Name instanceName(const QString &instance) const;
    Name hostName() const;

    static QString key(const Name &n);
    static bool nameEquals(const Name &a, const Name &b);
    static Name parseDotted(const QString &s);
    static void writeName(QByteArray &out, const Name &n);
    static bool readName(const QByteArray &pkt, int &pos, Name &out);
    static void writeRecord(QByteArray &out, const Record &r);
    static QByteArray buildResponse(const QList<Record> &answers, const QList<Record> &additional,
                                    quint16 id = 0, const QList<QPair<Name, quint16> > &questions = QList<QPair<Name, quint16> >());
    static QByteArray buildQuery(const QList<QPair<Name, quint16> > &questions);

    QString m_serviceType;    // "_salut._tcp"
    QString m_hostLabel;      // "salut-1a2b3c4d"
    QUdpSocket *m_socket = nullptr;
    QTimer *m_timer = nullptr;
    QSet<QString> m_joinedInterfaces;

    // published
    bool m_publishing = false;
    QString m_instance;
    quint16 m_port = 0;
    QMap<QString, QString> m_txt;
    int m_announcesLeft = 0;

    // browsed
    QHash<QString, Instance> m_instances;          // key(instanceName) -> instance
    QHash<QString, QHostAddress> m_hostAddresses;  // key(hostName) -> IPv4
    int m_queryCount = 0;
    qint64 m_nextQuery = 0;
};

#endif // MDNS_H
