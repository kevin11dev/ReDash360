#pragma once

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSslCertificate>
#include <QSslKey>
#include <QTcpServer>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include "virtualpad.h"

class QSslSocket;

// Settings > Controllers > Phone as Controller: a controller on your phone
// plays on ReDash360 over Wi-Fi. The phone opens a page from ReDash360 in its
// browser (Chrome or Safari), which reads the controller and sends what it
// does here; ReDash360 makes it a virtual Xbox 360 controller (virtualpad.h),
// so games, Steam and the dashboard see a real one. One per phone, up to four.
//
// The page and everything after it go over HTTPS, as browsers only let a page
// read a controller over a secure connection. The certificate is ReDash360's
// own (made once with openssl), so the phone warns about it the first time.
// A phone needs the 4-digit code shown on the TV, once; the page remembers it.
// Off until it's turned on. Linux only.
class PhoneControllers : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // This PC can make controllers (Linux, and /dev/uinput is allowed)
    Q_PROPERTY(bool possible READ possible CONSTANT)

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)

    // What to type on the phone: "192.168.1.20:8360" ("" without a network)
    Q_PROPERTY(QString address READ address NOTIFY changed)

    Q_PROPERTY(QString code READ code NOTIFY changed)

    // The phones that have connected: [{name, connected}]
    Q_PROPERTY(QVariantList phones READ phones NOTIFY changed)

    // What's in the way ("" when nothing is)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

    // This PC's firewall (ufw) is on, so the port may need opening
    Q_PROPERTY(bool firewall READ firewall NOTIFY changed)

    Q_PROPERTY(int port READ port CONSTANT)

public:
    // folder: where the certificate goes ("" for ReDash360's data folder)
    explicit PhoneControllers(QObject *parent = nullptr, const QString &folder = {}, quint16 port = 8360);
    ~PhoneControllers() override;

    bool possible() const;
    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    QString address() const { return m_address; }
    QString code() const { return m_code; }
    QVariantList phones() const;
    QString problem() const { return m_problem; }
    bool firewall() const { return m_firewall; }
    int port() const { return m_port; }

    // Look again for this PC's address (another network)
    Q_INVOKABLE void refresh();

    // A new code: every phone has to type it again
    Q_INVOKABLE void newCode();

signals:
    void changed();
    void phoneConnected(const QString &name);
    void phoneDisconnected(const QString &name);

private:
    struct Connection {
        QByteArray buffer;
        bool sniffed = false;                   // knows whether it's HTTPS or plain HTTP
        bool plain = false;                     // plain HTTP: sent on to HTTPS
        bool websocket = false;
        QString phone;                          // its phone's id, once it has the code
        QElapsedTimer heard;                    // since it last said anything
    };

    struct Phone {
        QString name;
        std::shared_ptr<VirtualPad> pad;        // shared: QHash copies
        QSslSocket *socket = nullptr;           // nullptr while it's away
        QElapsedTimer away;                     // since it went
        bool resting = true;                    // let go of everything already
        bool announced = false;                 // "connected" shown (once its controller's name is known)
    };

    class Server;

    bool start();
    void stop();
    bool loadCertificate();
    void incoming(qintptr descriptor);
    void readFrom(QSslSocket *socket);
    void handleRequest(QSslSocket *socket, Connection &connection);
    void handleFrames(QSslSocket *socket, Connection &connection);
    void handleMessage(QSslSocket *socket, Connection &connection, const QByteArray &text);
    void gone(QSslSocket *socket);
    void tick();
    void sendText(QSslSocket *socket, const QByteArray &text);
    void sendFrame(QSslSocket *socket, int opcode, const QByteArray &payload);
    void reply(QSslSocket *socket, const QByteArray &status, const QByteArray &headers,
               const QByteArray &body = {});

    QString m_folder;
    quint16 m_port;
    Server *m_server = nullptr;
    QSslCertificate m_certificate;
    QSslKey m_key;
    bool m_enabled = false;
    QString m_address;
    QString m_code;
    QString m_problem;
    bool m_firewall = false;
    QHash<QSslSocket *, Connection> m_connections;
    QHash<QString, Phone> m_phones;             // by the id each phone keeps
    QTimer m_ticker;
    int m_wrongCodes = 0;
    QDeadlineTimer m_lockedOut;                 // after too many wrong codes
};