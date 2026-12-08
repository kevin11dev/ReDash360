#include "phonecontrollers.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QSslSocket>
#include <QStandardPaths>

#include <algorithm>

namespace {

constexpr int MaxPhones = 4;
constexpr int MaxConnections = 16;
constexpr int QuietMs = 1000;           // a phone that says nothing this long lets go of everything
constexpr int SilentMs = 30000;         // ...and this long, is gone
constexpr int AwayMs = 60000;           // its controller stays this long, in case it comes back
constexpr int WrongCodes = 5;           // this many wrong codes in a row...
constexpr int LockOutMs = 30000;        // ...and nobody can try for this long

const QByteArray WebSocketGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

// A name for the list and the notification: the controller's name, as the
// phone's browser gives it
QString cleanName(const QString &name)
{
    QString clean;
    for (const QChar c : name) {
        if (c.isPrint())
            clean += c;
    }
    clean = clean.simplified().left(40);
    return clean.isEmpty() ? QStringLiteral("Phone") : clean;
}

QByteArray json(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

}

// Hands each new connection over, still plain: whether it's HTTPS or not is
// only known from its first byte
class PhoneControllers::Server : public QTcpServer
{
public:
    explicit Server(PhoneControllers *owner)
        : QTcpServer(owner)
        , m_owner(owner)
    {
    }

protected:
    void incomingConnection(qintptr descriptor) override { m_owner->incoming(descriptor); }

private:
    PhoneControllers *m_owner;
};

PhoneControllers::PhoneControllers(QObject *parent, const QString &folder, quint16 port)
    : QObject(parent)
    , m_folder(folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/ReDash360"
                                : folder)
    , m_port(port)
{
    QSettings settings;
    m_code = settings.value("phone/code").toString();
    if (m_code.size() != 4) {
        m_code = QString::number(QRandomGenerator::system()->bounded(10000)).rightJustified(4, '0');
        settings.setValue("phone/code", m_code);
    }

    m_ticker.setInterval(250);
    connect(&m_ticker, &QTimer::timeout, this, &PhoneControllers::tick);

    refresh();
    if (settings.value("phone/enabled").toBool()) {
        m_enabled = true;
        start();
    }
}

PhoneControllers::~PhoneControllers()
{
    m_phones.clear();                           // their controllers go
}

bool PhoneControllers::possible() const
{
    return VirtualPad::possible();
}

void PhoneControllers::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    m_enabled = on;
    QSettings().setValue("phone/enabled", on);
    if (on)
        start();
    else
        stop();
    emit changed();
}

bool PhoneControllers::start()
{
    m_problem.clear();
    if (!possible()) {
#ifdef Q_OS_LINUX
        m_problem = QStringLiteral("ReDash360 isn't allowed to make controllers yet. Restart the PC once "
                                   "after installing ReDash360, then try again.");
#else
        m_problem = QStringLiteral("Phone controllers work on Linux.");
#endif
        return false;
    }
    if (!QSslSocket::supportsSsl()) {
        qWarning("Phone controller: Qt has no TLS backend");
        m_problem = QStringLiteral("Qt can't make secure connections on this PC, and phones only read "
                                   "controllers over one. To fix it: sudo pacman -S openssl qt6-base");
        return false;
    }
    if (!loadCertificate())
        return false;
    if (!m_server) {
        m_server = new Server(this);
        if (!m_server->listen(QHostAddress::Any, m_port)) {
            qWarning("Phone controller: can't listen on port %d: %s", m_port, qPrintable(m_server->errorString()));
            m_problem = QStringLiteral("Something else on this PC is using port %1, so phones can't connect.")
                            .arg(m_port);
            delete m_server;
            m_server = nullptr;
            return false;
        }
    }
    m_ticker.start();
    refresh();
    qInfo("Phone controller: phones can connect at %s", qPrintable(m_address));
    return true;
}

void PhoneControllers::stop()
{
    m_ticker.stop();
    delete m_server;
    m_server = nullptr;
    for (auto it = m_connections.begin(); it != m_connections.end(); ++it) {
        if (it->websocket)
            sendText(it.key(), json({ { "t", "off" } }));
        it.key()->disconnectFromHost();
    }
    m_phones.clear();
    m_problem.clear();
}

// ReDash360's own certificate for HTTPS, made once with openssl
bool PhoneControllers::loadCertificate()
{
    if (!m_certificate.isNull() && !m_key.isNull())
        return true;
    QDir().mkpath(m_folder);
    const QString certificatePath = m_folder + "/phone-certificate.pem";
    const QString keyPath = m_folder + "/phone-key.pem";
    const auto read = [&] {
        QFile certificate(certificatePath), key(keyPath);
        if (!certificate.open(QIODevice::ReadOnly) || !key.open(QIODevice::ReadOnly))
            return false;
        m_certificate = QSslCertificate(certificate.readAll(), QSsl::Pem);
        m_key = QSslKey(key.readAll(), QSsl::Ec, QSsl::Pem);
        return !m_certificate.isNull() && !m_key.isNull()
               && m_certificate.expiryDate() > QDateTime::currentDateTime().addDays(30);
    };
    if (read())
        return true;

    const QString openssl = QStandardPaths::findExecutable("openssl");
    if (openssl.isEmpty()) {
        m_problem = QStringLiteral("Phone controllers need openssl for their secure connection. "
                                   "To get it: sudo pacman -S openssl");
        return false;
    }
    QProcess process;
    process.start(openssl, { "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1",
                            "-nodes", "-days", "3650", "-subj", "/CN=ReDash360",
                            "-keyout", keyPath, "-out", certificatePath });
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        qWarning("Phone controller: openssl couldn't make a certificate: %s",
                 qPrintable(QString::fromLocal8Bit(process.readAllStandardError()).trimmed()));
        m_problem = QStringLiteral("Couldn't make the secure connection's certificate.");
        return false;
    }
    QFile::setPermissions(keyPath, QFile::ReadOwner | QFile::WriteOwner);
    if (!read()) {
        m_problem = QStringLiteral("Couldn't read the secure connection's certificate.");
        return false;
    }
    qInfo("Phone controller: made a certificate in %s", qPrintable(m_folder));
    return true;
}

// This PC's address on the network, for the phone: Wi-Fi first, then
// Ethernet, and never the ones VPNs and containers make
void PhoneControllers::refresh()
{
    static const QStringList notNetworks = { "docker", "br-", "veth", "virbr", "vmnet", "vboxnet",
                                            "tailscale", "zt", "tun", "tap", "wg" };
    QString best;
    int bestRank = 99;
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface &network : interfaces) {
        const auto flags = network.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning)
            || (flags & QNetworkInterface::IsLoopBack) || (flags & QNetworkInterface::IsPointToPoint))
            continue;
        const QString name = network.name();
        if (std::any_of(notNetworks.cbegin(), notNetworks.cend(),
                        [&name](const QString &prefix) { return name.startsWith(prefix); }))
            continue;
        const int rank = network.type() == QNetworkInterface::Wifi ? 0
                         : network.type() == QNetworkInterface::Ethernet ? 1 : 2;
        const QList<QNetworkAddressEntry> entries = network.addressEntries();
        for (const QNetworkAddressEntry &entry : entries) {
            const QHostAddress ip = entry.ip();
            if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback() || ip.isLinkLocal())
                continue;
            if (rank < bestRank) {
                best = ip.toString();
                bestRank = rank;
            }
            break;
        }
    }
    m_address = best.isEmpty() ? QString() : best + ":" + QString::number(m_port);

    // ufw (CachyOS has it on) turns phones away until the port is allowed
    QFile ufw("/etc/ufw/ufw.conf");
    m_firewall = ufw.open(QIODevice::ReadOnly)
                 && QString::fromUtf8(ufw.readAll()).contains(QRegularExpression("^\\s*ENABLED\\s*=\\s*yes",
                                                                                 QRegularExpression::MultilineOption));
    emit changed();
}

void PhoneControllers::newCode()
{
    m_code = QString::number(QRandomGenerator::system()->bounded(10000)).rightJustified(4, '0');
    QSettings().setValue("phone/code", m_code);
    // Every phone types the new one: they're all sent away
    for (auto it = m_connections.begin(); it != m_connections.end(); ++it) {
        if (it->websocket && !it->phone.isEmpty()) {
            it->phone.clear();
            sendText(it.key(), json({ { "t", "code" } }));
            it.key()->disconnectFromHost();
        }
    }
    m_phones.clear();
    emit changed();
}

QVariantList PhoneControllers::phones() const
{
    QVariantList list;
    for (const Phone &phone : m_phones)
        list << QVariantMap { { "name", phone.name }, { "connected", phone.socket != nullptr } };
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString() < b.toMap().value("name").toString();
    });
    return list;
}

// ---- Connections ---------------------------------------------------------------

void PhoneControllers::incoming(qintptr descriptor)
{
    auto *socket = new QSslSocket(this);
    if (!socket->setSocketDescriptor(descriptor)) {
        delete socket;
        return;
    }
    if (m_connections.size() >= MaxConnections) {
        socket->abort();
        socket->deleteLater();
        return;
    }
    socket->setLocalCertificate(m_certificate);
    socket->setPrivateKey(m_key);
    socket->setPeerVerifyMode(QSslSocket::VerifyNone);
    connect(socket, &QSslSocket::readyRead, this, [this, socket] { readFrom(socket); });
    // Queued: whatever is reading from it finishes before it's forgotten
    connect(socket, &QSslSocket::disconnected, this, [this, socket] { gone(socket); }, Qt::QueuedConnection);
    Connection &connection = m_connections[socket];
    connection.heard.start();
}

void PhoneControllers::readFrom(QSslSocket *socket)
{
    const auto it = m_connections.find(socket);
    if (it == m_connections.end())
        return;
    Connection &connection = it.value();
    if (!connection.sniffed) {
        // HTTPS starts with its handshake (0x16); anything else is plain HTTP,
        // the address typed without "https://"
        char first = 0;
        if (socket->peek(&first, 1) != 1)
            return;
        connection.sniffed = true;
        if (first == 0x16) {
            socket->startServerEncryption();    // what comes from here on arrives decrypted
            return;
        }
        connection.plain = true;
    }
    connection.buffer += socket->readAll();
    connection.heard.restart();
    if (connection.buffer.size() > 65536) {
        socket->abort();
        return;
    }
    if (connection.websocket)
        handleFrames(socket, connection);
    else
        handleRequest(socket, connection);
}

void PhoneControllers::reply(QSslSocket *socket, const QByteArray &status, const QByteArray &headers,
                             const QByteArray &body)
{
    socket->write("HTTP/1.1 " + status + "\r\n" + headers + "Content-Length: " + QByteArray::number(body.size())
                  + "\r\nConnection: close\r\n\r\n" + body);
    socket->disconnectFromHost();
}

// One request: the page, the WebSocket the page talks over, or plain HTTP
// sent on to HTTPS
void PhoneControllers::handleRequest(QSslSocket *socket, Connection &connection)
{
    const int end = connection.buffer.indexOf("\r\n\r\n");
    if (end < 0) {
        if (connection.buffer.size() > 8192)
            socket->abort();
        return;
    }
    const QList<QByteArray> lines = connection.buffer.left(end).split('\n');
    connection.buffer.remove(0, end + 4);

    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
    const QByteArray method = request.value(0);
    const QByteArray path = request.value(1);
    QHash<QByteArray, QByteArray> headers;
    for (int i = 1; i < lines.size(); ++i) {
        const int colon = lines[i].indexOf(':');
        if (colon > 0)
            headers.insert(lines[i].left(colon).trimmed().toLower(), lines[i].mid(colon + 1).trimmed());
    }
    const QByteArray host = headers.value("host");
    static const QRegularExpression validHost("^[A-Za-z0-9.\\-\\[\\]:]{1,100}$");
    if (!validHost.match(QString::fromLatin1(host)).hasMatch()) {
        reply(socket, "400 Bad Request", "Content-Type: text/plain\r\n", "Bad request");
        return;
    }

    if (connection.plain) {
        reply(socket, "301 Moved Permanently", "Location: https://" + host + "/\r\n");
        return;
    }
    if (method != "GET") {
        reply(socket, "405 Method Not Allowed", "Content-Type: text/plain\r\n", "Not allowed");
        return;
    }

    if (path == "/ws") {
        const QByteArray key = headers.value("sec-websocket-key");
        if (headers.value("upgrade").toLower() != "websocket" || key.isEmpty()) {
            reply(socket, "400 Bad Request", "Content-Type: text/plain\r\n", "Bad request");
            return;
        }
        // Only the page itself: not another website open on the phone
        if (headers.value("origin").toLower() != "https://" + host.toLower()) {
            qWarning("Phone controller: turned away a connection from %s", headers.value("origin").constData());
            reply(socket, "403 Forbidden", "Content-Type: text/plain\r\n", "Forbidden");
            return;
        }
        const QByteArray accept = QCryptographicHash::hash(key + WebSocketGuid, QCryptographicHash::Sha1).toBase64();
        socket->write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                      "Sec-WebSocket-Accept: " + accept + "\r\n\r\n");
        connection.websocket = true;
        if (!connection.buffer.isEmpty())
            handleFrames(socket, connection);
        return;
    }

    if (path == "/" || path.startsWith("/?")) {
        QFile page(":/phone/controller.html");
        page.open(QIODevice::ReadOnly);
        reply(socket, "200 OK",
              "Content-Type: text/html; charset=utf-8\r\nCache-Control: no-cache\r\n"
              "Referrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n",
              page.readAll());
        return;
    }
    reply(socket, "404 Not Found", "Content-Type: text/plain\r\n", "Not here");
}

// WebSocket frames from the page: text messages, pings and goodbyes. A page
// sends small whole messages, so anything bigger or in pieces ends it
void PhoneControllers::handleFrames(QSslSocket *socket, Connection &connection)
{
    while (socket->state() == QAbstractSocket::ConnectedState) {
        const QByteArray &data = connection.buffer;
        if (data.size() < 2)
            return;
        const quint8 first = quint8(data[0]);
        const quint8 second = quint8(data[1]);
        const bool final = first & 0x80;
        const int opcode = first & 0x0f;
        quint64 length = second & 0x7f;
        int at = 2;
        if (length == 126) {
            if (data.size() < 4)
                return;
            length = (quint8(data[2]) << 8) | quint8(data[3]);
            at = 4;
        } else if (length == 127) {
            if (data.size() < 10)
                return;
            length = 0;
            for (int i = 0; i < 8; ++i)
                length = (length << 8) | quint8(data[2 + i]);
            at = 10;
        }
        if (!(second & 0x80) || !final || opcode == 0 || (first & 0x70) || length > 4096) {
            socket->abort();                    // not what a browser sends
            return;
        }
        if (quint64(data.size()) < at + 4 + length)
            return;
        const QByteArray mask = data.mid(at, 4);
        QByteArray payload = data.mid(at + 4, int(length));
        for (int i = 0; i < payload.size(); ++i)
            payload[i] = char(payload[i] ^ mask[i % 4]);
        connection.buffer.remove(0, at + 4 + int(length));

        switch (opcode) {
        case 0x1:                               // text
            handleMessage(socket, connection, payload);
            break;
        case 0x8:                               // goodbye
            sendFrame(socket, 0x8, payload.left(2));
            socket->disconnectFromHost();
            return;
        case 0x9:                               // ping
            sendFrame(socket, 0xA, payload);
            break;
        default:
            break;
        }
    }
}

// What the page says: hello (with the code), where the controller is, or that
// it's put away for now
void PhoneControllers::handleMessage(QSslSocket *socket, Connection &connection, const QByteArray &text)
{
    const QJsonObject message = QJsonDocument::fromJson(text).object();
    const QString type = message.value("t").toString();

    if (type == "hello") {
        if (!connection.phone.isEmpty())
            return;
        if (!m_lockedOut.hasExpired()) {
            sendText(socket, json({ { "t", "wait" }, { "seconds", int((m_lockedOut.remainingTime() + 999) / 1000) } }));
            return;
        }
        if (message.value("code").toString() != m_code) {
            qInfo("Phone controller: a phone typed the wrong code");
            if (++m_wrongCodes >= WrongCodes) {
                m_wrongCodes = 0;
                m_lockedOut.setRemainingTime(LockOutMs);
            }
            sendText(socket, json({ { "t", "wrong" } }));
            return;
        }
        m_wrongCodes = 0;

        static const QRegularExpression validId("^[A-Za-z0-9-]{8,64}$");
        const QString id = message.value("id").toString();
        if (!validId.match(id).hasMatch()) {
            sendText(socket, json({ { "t", "error" }, { "why", "Reload the page, then try again." } }));
            return;
        }
        if (!m_phones.contains(id) && m_phones.size() >= MaxPhones) {
            sendText(socket, json({ { "t", "full" } }));
            return;
        }

        Phone &phone = m_phones[id];
        phone.name = cleanName(message.value("name").toString());
        if (!phone.pad) {
            phone.pad = std::make_shared<VirtualPad>();
            if (!phone.pad->open("ReDash360 Phone Controller")) {
                m_phones.remove(id);
                sendText(socket, json({ { "t", "error" },
                                       { "why", "ReDash360 couldn't make a controller for it. Restart the PC "
                                               "once after installing ReDash360, then try again." } }));
                return;
            }
        }
        // The same phone again (its page reloaded): the old connection goes
        QSslSocket *before = phone.socket;
        if (before && before != socket) {
            const auto old = m_connections.find(before);
            if (old != m_connections.end())
                old->phone.clear();
            before->disconnectFromHost();
        }
        phone.socket = socket;
        phone.away.invalidate();
        connection.phone = id;
        sendText(socket, json({ { "t", "ok" } }));
        qInfo("Phone controller: connected");
        emit changed();
        return;
    }

    const auto found = m_phones.find(connection.phone);
    if (connection.phone.isEmpty() || found == m_phones.end() || found->socket != socket)
        return;
    Phone &phone = found.value();

    if (type == "pad") {
        VirtualPad::State state;
        state.buttons = unsigned(message.value("b").toDouble()) & ((1u << VirtualPad::ButtonCount) - 1);
        const QJsonArray sticks = message.value("s").toArray();
        state.leftX = sticks.at(0).toDouble();
        state.leftY = sticks.at(1).toDouble();
        state.rightX = sticks.at(2).toDouble();
        state.rightY = sticks.at(3).toDouble();
        state.lt = message.value("lt").toDouble();
        state.rt = message.value("rt").toDouble();
        phone.pad->update(state);
        phone.resting = false;
    } else if (type == "rest") {
        phone.pad->release();
        phone.resting = true;
    } else if (type == "name") {
        const QString name = cleanName(message.value("name").toString());
        if (name != phone.name) {
            phone.name = name;
            emit changed();
        }
    }

    // The page sends its controller's name before the first buttons, so the
    // notification can say "GameSir X5 Lite" rather than just "Phone"
    if (!phone.announced && (type == "pad" || type == "name")) {
        phone.announced = true;
        qInfo("Phone controller: %s connected", qPrintable(phone.name));
        emit phoneConnected(phone.name);
    }
}

void PhoneControllers::gone(QSslSocket *socket)
{
    const Connection connection = m_connections.take(socket);
    socket->deleteLater();
    const auto it = m_phones.find(connection.phone);
    if (connection.phone.isEmpty() || it == m_phones.end() || it->socket != socket)
        return;
    it->socket = nullptr;
    it->pad->release();
    it->resting = true;
    it->away.start();
    qInfo("Phone controller: %s went", qPrintable(it->name));
    if (it->announced) {
        it->announced = false;
        emit phoneDisconnected(it->name);
    }
    emit changed();
}

// Four times a second: a phone that's gone quiet lets go of everything (a
// button can't stay held), and one that's been away a minute loses its
// controller
void PhoneControllers::tick()
{
    for (auto it = m_connections.begin(); it != m_connections.end(); ++it) {
        Connection &connection = it.value();
        const qint64 quiet = connection.heard.elapsed();
        if (!connection.websocket) {
            if (quiet > 10000)
                it.key()->abort();
            continue;
        }
        const auto phone = m_phones.find(connection.phone);
        if (phone != m_phones.end() && phone->socket == it.key() && quiet > QuietMs && !phone->resting) {
            phone->pad->release();
            phone->resting = true;
        }
        if (quiet > SilentMs)
            it.key()->abort();
    }

    bool removed = false;
    for (auto it = m_phones.begin(); it != m_phones.end();) {
        if (!it->socket && it->away.isValid() && it->away.elapsed() > AwayMs) {
            qInfo("Phone controller: %s's controller is gone", qPrintable(it->name));
            it = m_phones.erase(it);
            removed = true;
        } else {
            ++it;
        }
    }
    if (removed)
        emit changed();
}

void PhoneControllers::sendText(QSslSocket *socket, const QByteArray &text)
{
    sendFrame(socket, 0x1, text);
}

void PhoneControllers::sendFrame(QSslSocket *socket, int opcode, const QByteArray &payload)
{
    QByteArray frame;
    frame.append(char(0x80 | opcode));
    if (payload.size() < 126) {
        frame.append(char(payload.size()));
    } else if (payload.size() < 65536) {
        frame.append(char(126));
        frame.append(char((payload.size() >> 8) & 0xff));
        frame.append(char(payload.size() & 0xff));
    } else {
        frame.append(char(127));
        for (int i = 7; i >= 0; --i)
            frame.append(char((quint64(payload.size()) >> (8 * i)) & 0xff));
    }
    socket->write(frame + payload);
}