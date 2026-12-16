#include "mdns.h"

#include <QDateTime>
#include <QDebug>
#include <QNetworkInterface>
#include <QTimer>
#include <QUdpSocket>
#include <QtEndian>

namespace {
const quint16 MDNS_PORT = 5353;
const QHostAddress MDNS_GROUP(QStringLiteral("224.0.0.251"));

enum { TYPE_A = 1, TYPE_PTR = 12, TYPE_TXT = 16, TYPE_SRV = 33, TYPE_ANY = 255 };

const quint32 TTL_HOST = 120;     // SRV, A (RFC 6762 §10)
const quint32 TTL_OTHER = 4500;   // PTR, TXT

// A peer that stops answering our periodic queries (Wi-Fi off, app killed without a
// goodbye packet) is dropped after this delay, rather than after the 75 min PTR TTL.
const qint64 LIVENESS_MS = 150 * 1000;
const qint64 QUERY_INTERVAL_MS = 30 * 1000;

qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }

void put16(QByteArray &out, quint16 v)
{
    out.append(char(v >> 8));
    out.append(char(v & 0xff));
}

void put32(QByteArray &out, quint32 v)
{
    put16(out, quint16(v >> 16));
    put16(out, quint16(v & 0xffff));
}

bool get16(const QByteArray &pkt, int &pos, quint16 &v)
{
    if (pos + 2 > pkt.size())
        return false;
    v = quint16((quint8(pkt[pos]) << 8) | quint8(pkt[pos + 1]));
    pos += 2;
    return true;
}

bool get32(const QByteArray &pkt, int &pos, quint32 &v)
{
    quint16 hi, lo;
    if (!get16(pkt, pos, hi) || !get16(pkt, pos, lo))
        return false;
    v = (quint32(hi) << 16) | lo;
    return true;
}
} // namespace

Mdns::Mdns(const QString &serviceType, const QString &hostLabel, QObject *parent)
    : QObject(parent), m_serviceType(serviceType), m_hostLabel(hostLabel)
{
}

Mdns::~Mdns()
{
    stop();
}

bool Mdns::start()
{
    if (m_socket)
        return true;
    m_socket = new QUdpSocket(this);
    if (!m_socket->bind(QHostAddress::AnyIPv4, MDNS_PORT,
                        QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        qWarning() << "mDNS: bind 5353 failed:" << m_socket->errorString();
        delete m_socket;
        m_socket = nullptr;
        return false;
    }
    m_socket->setSocketOption(QAbstractSocket::MulticastTtlOption, 255);
    m_socket->setSocketOption(QAbstractSocket::MulticastLoopbackOption, 1);
    connect(m_socket, &QUdpSocket::readyRead, this, &Mdns::readPending);

    refreshInterfaces();

    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &Mdns::tick);
    m_timer->start();

    m_queryCount = 0;
    m_nextQuery = 0;
    tick();
    return true;
}

void Mdns::stop()
{
    if (!m_socket)
        return;
    unpublish();
    delete m_timer;
    m_timer = nullptr;
    delete m_socket;
    m_socket = nullptr;
    m_joinedInterfaces.clear();
    bool hadServices = !services().isEmpty();
    m_instances.clear();
    m_hostAddresses.clear();
    if (hadServices)
        emit servicesChanged();
}

// ---------------------------------------------------------------- names

Mdns::Name Mdns::parseDotted(const QString &s)
{
    Name n;
    for (const QString &part : s.split(QLatin1Char('.'), QString::SkipEmptyParts))
        n << part.toUtf8();
    return n;
}

Mdns::Name Mdns::serviceName() const
{
    return parseDotted(m_serviceType + QStringLiteral(".local"));
}

Mdns::Name Mdns::instanceName(const QString &instance) const
{
    // The instance label is a single DNS label, dots and all (max 63 bytes).
    Name n;
    n << instance.toUtf8().left(63);
    n << serviceName();
    return n;
}

Mdns::Name Mdns::hostName() const
{
    return parseDotted(m_hostLabel + QStringLiteral(".local"));
}

QString Mdns::key(const Name &n)
{
    QByteArray k;
    for (const QByteArray &label : n) {
        k += label.toLower();   // ASCII-only case folding, as DNS does
        k += '\x1f';
    }
    return QString::fromUtf8(k);
}

bool Mdns::nameEquals(const Name &a, const Name &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        if (a[i].toLower() != b[i].toLower())
            return false;
    }
    return true;
}

void Mdns::writeName(QByteArray &out, const Name &n)
{
    for (const QByteArray &label : n) {
        QByteArray l = label.left(63);
        out.append(char(l.size()));
        out.append(l);
    }
    out.append('\0');
}

bool Mdns::readName(const QByteArray &pkt, int &pos, Name &out)
{
    out.clear();
    int p = pos;
    bool jumped = false;
    int guard = 0;
    while (true) {
        if (p >= pkt.size() || ++guard > 128)
            return false;
        quint8 len = quint8(pkt[p]);
        if ((len & 0xC0) == 0xC0) {
            if (p + 1 >= pkt.size())
                return false;
            int target = ((len & 0x3F) << 8) | quint8(pkt[p + 1]);
            if (!jumped)
                pos = p + 2;
            jumped = true;
            p = target;
            continue;
        }
        if (len == 0) {
            if (!jumped)
                pos = p + 1;
            return true;
        }
        if (p + 1 + len > pkt.size())
            return false;
        out << pkt.mid(p + 1, len);
        p += 1 + len;
    }
}

// ---------------------------------------------------------------- packets

void Mdns::writeRecord(QByteArray &out, const Record &r)
{
    writeName(out, r.name);
    put16(out, r.type);
    put16(out, quint16((r.cls & 0x7fff) | (r.cacheFlush ? 0x8000 : 0)));
    put32(out, r.ttl);

    QByteArray rdata;
    switch (r.type) {
    case TYPE_PTR:
        writeName(rdata, r.target);
        break;
    case TYPE_SRV:
        put16(rdata, 0);   // priority
        put16(rdata, 0);   // weight
        put16(rdata, r.port);
        writeName(rdata, r.target);
        break;
    case TYPE_TXT:
        if (r.txt.isEmpty())
            rdata.append('\0');
        for (const QByteArray &s : r.txt) {
            QByteArray e = s.left(255);
            rdata.append(char(e.size()));
            rdata.append(e);
        }
        break;
    case TYPE_A: {
        quint32 ip = r.address.toIPv4Address();
        put32(rdata, ip);
        break;
    }
    default:
        break;
    }
    put16(out, quint16(rdata.size()));
    out.append(rdata);
}

QByteArray Mdns::buildResponse(const QList<Record> &answers, const QList<Record> &additional,
                               quint16 id, const QList<QPair<Name, quint16> > &questions)
{
    QByteArray out;
    put16(out, id);
    put16(out, 0x8400);   // response, authoritative
    put16(out, quint16(questions.size()));
    put16(out, quint16(answers.size()));
    put16(out, 0);
    put16(out, quint16(additional.size()));
    for (const auto &q : questions) {
        writeName(out, q.first);
        put16(out, q.second);
        put16(out, 1);
    }
    for (const Record &r : answers)
        writeRecord(out, r);
    for (const Record &r : additional)
        writeRecord(out, r);
    return out;
}

QByteArray Mdns::buildQuery(const QList<QPair<Name, quint16> > &questions)
{
    QByteArray out;
    put16(out, 0);
    put16(out, 0);
    put16(out, quint16(questions.size()));
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    for (const auto &q : questions) {
        writeName(out, q.first);
        put16(out, q.second);
        put16(out, 1);   // IN, multicast response wanted
    }
    return out;
}

void Mdns::sendPacket(const QByteArray &pkt)
{
    if (!m_socket)
        return;
    for (const QString &ifName : m_joinedInterfaces) {
        QNetworkInterface iface = QNetworkInterface::interfaceFromName(ifName);
        if (!iface.isValid())
            continue;
        m_socket->setMulticastInterface(iface);
        m_socket->writeDatagram(pkt, MDNS_GROUP, MDNS_PORT);
    }
}

// ---------------------------------------------------------------- interfaces

void Mdns::refreshInterfaces()
{
    if (!m_socket)
        return;
    QSet<QString> current;
    for (const QNetworkInterface &iface : QNetworkInterface::allInterfaces()) {
        QNetworkInterface::InterfaceFlags f = iface.flags();
        if (!(f & QNetworkInterface::IsUp) || !(f & QNetworkInterface::IsRunning)
            || !(f & QNetworkInterface::CanMulticast) || (f & QNetworkInterface::IsLoopBack)
            || (f & QNetworkInterface::IsPointToPoint))
            continue;
        bool hasV4 = false;
        for (const QNetworkAddressEntry &e : iface.addressEntries())
            hasV4 |= e.ip().protocol() == QAbstractSocket::IPv4Protocol;
        if (!hasV4)
            continue;
        current.insert(iface.name());
        if (!m_joinedInterfaces.contains(iface.name())) {
            if (m_socket->joinMulticastGroup(MDNS_GROUP, iface)) {
                qDebug() << "mDNS: joined group on" << iface.name();
                m_joinedInterfaces.insert(iface.name());
                // New network: announce ourselves and look around right away
                if (m_publishing)
                    m_announcesLeft = 2;
                m_queryCount = 0;
                m_nextQuery = 0;
            } else {
                qWarning() << "mDNS: join failed on" << iface.name() << m_socket->errorString();
            }
        }
    }
    for (const QString &name : m_joinedInterfaces.toList()) {
        if (!current.contains(name)) {
            m_socket->leaveMulticastGroup(MDNS_GROUP, QNetworkInterface::interfaceFromName(name));
            m_joinedInterfaces.remove(name);
        }
    }
}

QList<QHostAddress> Mdns::localAddresses() const
{
    QList<QHostAddress> result;
    for (const QString &name : m_joinedInterfaces) {
        QNetworkInterface iface = QNetworkInterface::interfaceFromName(name);
        for (const QNetworkAddressEntry &e : iface.addressEntries()) {
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol)
                result << e.ip();
        }
    }
    return result;
}

// ---------------------------------------------------------------- publishing

QList<Mdns::Record> Mdns::ownRecords(quint32 ttlScale) const
{
    QList<Record> recs;
    Name inst = instanceName(m_instance);

    Record ptr;
    ptr.name = serviceName();
    ptr.type = TYPE_PTR;
    ptr.ttl = TTL_OTHER * ttlScale;
    ptr.target = inst;
    recs << ptr;

    Record srv;
    srv.name = inst;
    srv.type = TYPE_SRV;
    srv.cacheFlush = true;
    srv.ttl = TTL_HOST * ttlScale;
    srv.port = m_port;
    srv.target = hostName();
    recs << srv;

    Record txt;
    txt.name = inst;
    txt.type = TYPE_TXT;
    txt.cacheFlush = true;
    txt.ttl = TTL_OTHER * ttlScale;
    for (auto it = m_txt.constBegin(); it != m_txt.constEnd(); ++it)
        txt.txt << (it.key() + QLatin1Char('=') + it.value()).toUtf8();
    recs << txt;

    for (const QHostAddress &addr : localAddresses()) {
        Record a;
        a.name = hostName();
        a.type = TYPE_A;
        a.cacheFlush = true;
        a.ttl = TTL_HOST * ttlScale;
        a.address = addr;
        recs << a;
    }
    return recs;
}

void Mdns::announce(quint32 ttlScale)
{
    if (!m_socket || m_instance.isEmpty())
        return;
    sendPacket(buildResponse(ownRecords(ttlScale), QList<Record>()));
}

void Mdns::publish(const QString &instance, quint16 port, const QMap<QString, QString> &txt)
{
    m_instance = instance;
    m_port = port;
    m_txt = txt;
    m_publishing = true;
    announce(1);
    m_announcesLeft = 1;   // RFC 6762 §8.3: announce at least twice, one second apart
}

void Mdns::updateTxt(const QMap<QString, QString> &txt)
{
    m_txt = txt;
    if (!m_publishing)
        return;
    announce(1);
    m_announcesLeft = 1;
}

void Mdns::rename(const QString &instance)
{
    if (instance == m_instance)
        return;
    if (m_publishing)
        announce(0);   // goodbye for the old name
    m_instance = instance;
    if (m_publishing) {
        announce(1);
        m_announcesLeft = 1;
    }
}

void Mdns::unpublish()
{
    if (m_publishing)
        announce(0);
    m_publishing = false;
    m_announcesLeft = 0;
}

// ---------------------------------------------------------------- receiving

void Mdns::readPending()
{
    while (m_socket && m_socket->hasPendingDatagrams()) {
        QByteArray pkt;
        pkt.resize(int(m_socket->pendingDatagramSize()));
        QHostAddress from;
        quint16 fromPort = 0;
        qint64 n = m_socket->readDatagram(pkt.data(), pkt.size(), &from, &fromPort);
        if (n <= 0)
            continue;
        pkt.resize(int(n));
        handlePacket(pkt, from, fromPort);
    }
}

void Mdns::handlePacket(const QByteArray &pkt, const QHostAddress &from, quint16 fromPort)
{
    int pos = 0;
    quint16 id, flags, qd, an, ns, ar;
    if (!get16(pkt, pos, id) || !get16(pkt, pos, flags) || !get16(pkt, pos, qd)
        || !get16(pkt, pos, an) || !get16(pkt, pos, ns) || !get16(pkt, pos, ar))
        return;

    QList<QPair<Name, quint16> > questions;
    for (int i = 0; i < qd; ++i) {
        Name n;
        quint16 type, cls;
        if (!readName(pkt, pos, n) || !get16(pkt, pos, type) || !get16(pkt, pos, cls))
            return;
        questions << qMakePair(n, type);
    }

    QList<Record> records;
    int total = an + ns + ar;
    for (int i = 0; i < total; ++i) {
        Record r;
        quint16 cls, rdlen;
        if (!readName(pkt, pos, r.name) || !get16(pkt, pos, r.type) || !get16(pkt, pos, cls)
            || !get32(pkt, pos, r.ttl) || !get16(pkt, pos, rdlen))
            return;
        r.cls = cls & 0x7fff;
        r.cacheFlush = cls & 0x8000;
        int end = pos + rdlen;
        if (end > pkt.size())
            return;
        int p = pos;
        switch (r.type) {
        case TYPE_PTR:
            readName(pkt, p, r.target);
            break;
        case TYPE_SRV: {
            quint16 prio, weight;
            if (get16(pkt, p, prio) && get16(pkt, p, weight) && get16(pkt, p, r.port))
                readName(pkt, p, r.target);
            break;
        }
        case TYPE_TXT:
            while (p < end) {
                int len = quint8(pkt[p]);
                if (p + 1 + len > end)
                    break;
                if (len > 0)
                    r.txt << pkt.mid(p + 1, len);
                p += 1 + len;
            }
            break;
        case TYPE_A:
            if (rdlen == 4) {
                quint32 ip = 0;
                get32(pkt, p, ip);
                r.address = QHostAddress(ip);
            }
            break;
        default:
            break;
        }
        pos = end;
        // Known-answer records in a query (i < an) are ignored on purpose: always answering
        // is harmless here and keeps the responder simple.
        if (flags & 0x8000)
            records << r;
    }

    if (flags & 0x8000)
        handleRecords(records);
    else if (!questions.isEmpty())
        handleQuery(pkt, questions, id, from, fromPort);
}

void Mdns::handleQuery(const QByteArray &, const QList<QPair<Name, quint16> > &questions,
                       quint16 id, const QHostAddress &from, quint16 fromPort)
{
    if (!m_publishing)
        return;

    const QList<Record> own = ownRecords(1);
    const Name service = serviceName();
    const Name inst = instanceName(m_instance);
    const Name host = hostName();
    const Name meta = parseDotted(QStringLiteral("_services._dns-sd._udp.local"));

    QList<Record> answers, additional;
    QSet<QString> used;
    auto add = [&](QList<Record> &list, const Record &r) {
        QString k = key(r.name) + QString::number(r.type) + r.address.toString();
        if (used.contains(k))
            return;
        used.insert(k);
        list << r;
    };
    auto addOwn = [&](QList<Record> &list, const Name &name, quint16 type) {
        for (const Record &r : own) {
            if (r.type == type && nameEquals(r.name, name))
                add(list, r);
        }
    };

    for (const auto &q : questions) {
        quint16 t = q.second;
        bool any = t == TYPE_ANY;
        if (nameEquals(q.first, service) && (t == TYPE_PTR || any)) {
            addOwn(answers, service, TYPE_PTR);
        } else if (nameEquals(q.first, inst)) {
            if (t == TYPE_SRV || any)
                addOwn(answers, inst, TYPE_SRV);
            if (t == TYPE_TXT || any)
                addOwn(answers, inst, TYPE_TXT);
        } else if (nameEquals(q.first, host) && (t == TYPE_A || any)) {
            addOwn(answers, host, TYPE_A);
        } else if (nameEquals(q.first, meta) && (t == TYPE_PTR || any)) {
            Record r;
            r.name = meta;
            r.type = TYPE_PTR;
            r.ttl = TTL_OTHER;
            r.target = service;
            add(answers, r);
        }
    }
    if (answers.isEmpty())
        return;

    // Additional records (RFC 6763 §12) so the asker can resolve in one round trip
    for (const Record &r : QList<Record>(answers)) {
        if (r.type == TYPE_PTR && nameEquals(r.name, service)) {
            addOwn(additional, inst, TYPE_SRV);
            addOwn(additional, inst, TYPE_TXT);
            addOwn(additional, host, TYPE_A);
        } else if (r.type == TYPE_SRV) {
            addOwn(additional, host, TYPE_A);
        }
    }

    if (fromPort != MDNS_PORT) {
        // Legacy unicast query (RFC 6762 §6.7): reply directly, echoing id and questions
        QList<Record> a = answers;
        for (Record &r : a) {
            r.cacheFlush = false;
            r.ttl = qMin<quint32>(r.ttl, 10);
        }
        m_socket->writeDatagram(buildResponse(a, QList<Record>(), id, questions), from, fromPort);
        return;
    }
    sendPacket(buildResponse(answers, additional));
}

void Mdns::handleRecords(const QList<Record> &records)
{
    auto signature = [this]() {
        QStringList parts;
        for (const MdnsService &s : services()) {
            QStringList txt;
            for (auto it = s.txt.constBegin(); it != s.txt.constEnd(); ++it)
                txt << it.key() + QLatin1Char('=') + it.value();
            parts << s.instance + QLatin1Char('@') + s.address.toString() + QLatin1Char(':')
                         + QString::number(s.port) + QLatin1Char('{') + txt.join(QLatin1Char(',')) + QLatin1Char('}');
        }
        parts.sort();
        return parts.join(QLatin1Char('\n'));
    };
    const QString before = signature();
    const Name service = serviceName();
    const qint64 t = now();

    auto isInstanceOfService = [&](const Name &n) {
        if (n.size() != service.size() + 1)
            return false;
        return nameEquals(n.mid(1), service);
    };

    // PTR first, so SRV/TXT of a newly announced instance in the same packet are kept
    for (const Record &r : records) {
        if (r.type != TYPE_PTR || !nameEquals(r.name, service) || !isInstanceOfService(r.target))
            continue;
        QString k = key(r.target);
        if (r.ttl == 0) {
            m_instances.remove(k);
            continue;
        }
        Instance &inst = m_instances[k];
        inst.label = QString::fromUtf8(r.target.first());
        inst.lastSeen = t;
        inst.expires = t + qint64(r.ttl) * 1000;
    }

    const QList<QHostAddress> locals = localAddresses();
    for (const Record &r : records) {
        if (r.type == TYPE_SRV || r.type == TYPE_TXT) {
            auto it = m_instances.find(key(r.name));
            if (it == m_instances.end())
                continue;
            it->lastSeen = t;
            if (r.type == TYPE_SRV) {
                it->hasSrv = r.ttl > 0;
                it->port = r.port;
                it->target = r.target;
            } else if (r.ttl > 0) {
                it->txt.clear();
                for (const QByteArray &entry : r.txt) {
                    int eq = entry.indexOf('=');
                    if (eq > 0)
                        it->txt.insert(QString::fromUtf8(entry.left(eq)), QString::fromUtf8(entry.mid(eq + 1)));
                    else
                        it->txt.insert(QString::fromUtf8(entry), QString());
                }
            }
        } else if (r.type == TYPE_A) {
            QString k = key(r.name);
            if (r.ttl == 0) {
                if (m_hostAddresses.value(k) == r.address)
                    m_hostAddresses.remove(k);
                continue;
            }
            // A host may announce several addresses (one per interface): prefer the one
            // on a subnet we are on, so the TCP connection goes over the shared LAN.
            bool onOurSubnet = false;
            for (const QHostAddress &local : locals)
                onOurSubnet |= r.address.isInSubnet(local, 24);
            if (onOurSubnet || !m_hostAddresses.contains(k))
                m_hostAddresses.insert(k, r.address);
        }
    }

    if (signature() != before)
        emit servicesChanged();
}

// ---------------------------------------------------------------- browsing

QList<MdnsService> Mdns::services() const
{
    QList<MdnsService> result;
    for (const Instance &inst : m_instances) {
        if (!inst.hasSrv)
            continue;
        QHostAddress addr = m_hostAddresses.value(key(inst.target));
        if (addr.isNull())
            continue;
        MdnsService s;
        s.instance = inst.label;
        s.txt = inst.txt;
        s.address = addr;
        s.port = inst.port;
        result << s;
    }
    return result;
}

void Mdns::sendBrowseQuery()
{
    QList<QPair<Name, quint16> > q;
    q << qMakePair(serviceName(), quint16(TYPE_PTR));
    sendPacket(buildQuery(q));
}

void Mdns::resolveMissing()
{
    QList<QPair<Name, quint16> > q;
    for (auto it = m_instances.constBegin(); it != m_instances.constEnd(); ++it) {
        Name inst;
        inst << it->label.toUtf8();
        inst << serviceName();
        if (!it->hasSrv) {
            q << qMakePair(inst, quint16(TYPE_SRV));
            q << qMakePair(inst, quint16(TYPE_TXT));
        } else if (!m_hostAddresses.contains(key(it->target))) {
            q << qMakePair(it->target, quint16(TYPE_A));
        }
    }
    if (!q.isEmpty())
        sendPacket(buildQuery(q));
}

void Mdns::tick()
{
    static int ticks = 0;
    if (++ticks % 10 == 0)
        refreshInterfaces();

    const qint64 t = now();

    if (m_announcesLeft > 0) {
        --m_announcesLeft;
        announce(1);
    }

    if (t >= m_nextQuery) {
        sendBrowseQuery();
        ++m_queryCount;
        // 1 s, 3 s, then every 30 s (RFC 6762 §5.2 style back-off)
        qint64 delay = m_queryCount == 1 ? 1000 : m_queryCount == 2 ? 2000 : QUERY_INTERVAL_MS;
        m_nextQuery = t + delay;
    }

    bool changed = false;
    for (auto it = m_instances.begin(); it != m_instances.end();) {
        if (t > it->expires || t - it->lastSeen > LIVENESS_MS) {
            bool wasResolved = it->hasSrv;
            it = m_instances.erase(it);
            changed |= wasResolved;
        } else {
            ++it;
        }
    }
    if (changed)
        emit servicesChanged();

    resolveMissing();
}
