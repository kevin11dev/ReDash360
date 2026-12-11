#include "screendim.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>

#ifdef HAVE_QTDBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

namespace {

#ifdef HAVE_QTDBUS
QDBusMessage screenSaverCall(const QString &method)
{
    return QDBusMessage::createMethodCall("org.freedesktop.ScreenSaver", "/ScreenSaver",
                                          "org.freedesktop.ScreenSaver", method);
}

void letScreenDim(uint cookie)
{
    QDBusMessage call = screenSaverCall("UnInhibit");
    call << cookie;
    QDBusConnection::sessionBus().send(call);   // nothing to wait for
}
#endif

} // namespace

ScreenDim::ScreenDim(QObject *parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::VeryCoarseTimer);  // to the second is plenty
    connect(&m_timer, &QTimer::timeout, this, &ScreenDim::check);
}

ScreenDim::~ScreenDim()
{
    if (m_filtering && QCoreApplication::instance())
        QCoreApplication::instance()->removeEventFilter(this);
    keepScreenOn(false);
}

void ScreenDim::setMinutes(int minutes)
{
    minutes = qMax(0, minutes);
    if (minutes == m_minutes)
        return;
    m_minutes = minutes;
    emit minutesChanged();
    update();
}

void ScreenDim::setWatching(bool watching)
{
    if (watching == m_watching)
        return;
    m_watching = watching;
    emit watchingChanged();
    update();
}

// On (a time set, the dashboard in front): count from now, listen to every
// press, and keep the desktop from dimming. Off: none of that, and never dark.
void ScreenDim::update()
{
    const bool on = this->on();
    if (on != m_filtering) {
        m_filtering = on;
        if (on)
            QCoreApplication::instance()->installEventFilter(this);
        else
            QCoreApplication::instance()->removeEventFilter(this);
    }
    keepScreenOn(on);
    m_wakeKey = 0;
    m_wakeButton = false;
    if (on) {
        m_lastInput.start();
        m_timer.start(m_minutes * 60000);
    } else {
        m_timer.stop();
    }
    setDimmed(false);
}

// The time's up, unless something was pressed since it was set: then it
// waits the rest
void ScreenDim::check()
{
    if (!on())
        return;
    const qint64 left = qint64(m_minutes) * 60000 - m_lastInput.elapsed();
    if (left > 0)
        m_timer.start(int(left));
    else
        setDimmed(true);
}

void ScreenDim::setDimmed(bool dimmed)
{
    if (dimmed == m_dimmed)
        return;
    m_dimmed = dimmed;
    emit dimmedChanged();
    if (!dimmed && on())
        m_timer.start(m_minutes * 60000);       // count again from now
}

// Each press reaches the window first, then the dashboard's items (through
// here again), so only what comes to a window counts. Dark, the first press
// wakes it and goes no further: its key (and that key's repeats) until it's
// let go, or the click. A shortcut (the Xbox button opens the Guide) is kept
// from it too.
bool ScreenDim::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::ShortcutOverride:
    case QEvent::KeyPress: {
        if (event->type() == QEvent::KeyPress && !watched->isWindowType())
            return false;
        const int key = static_cast<QKeyEvent *>(event)->key();
        m_lastInput.restart();
        if (m_dimmed) {
            setDimmed(false);
            m_wakeKey = key;
        }
        if (m_wakeKey != 0 && key == m_wakeKey) {
            event->accept();                    // so no shortcut takes it either
            return true;
        }
        return false;
    }
    case QEvent::KeyRelease: {
        if (!watched->isWindowType())
            return false;
        const auto *release = static_cast<QKeyEvent *>(event);
        m_lastInput.restart();
        if (m_wakeKey == 0 || release->key() != m_wakeKey)
            return false;
        if (!release->isAutoRepeat())
            m_wakeKey = 0;
        return true;
    }
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::TouchBegin:
    case QEvent::Wheel:
        if (!watched->isWindowType())
            return false;
        m_lastInput.restart();
        if (!m_dimmed)
            return false;
        setDimmed(false);
        m_wakeButton = event->type() != QEvent::Wheel;
        return true;
    case QEvent::MouseButtonRelease:
    case QEvent::TouchEnd:
        if (!watched->isWindowType())
            return false;
        m_lastInput.restart();
        if (!m_wakeButton)
            return false;
        m_wakeButton = false;
        return true;
    case QEvent::MouseMove: {
        if (!watched->isWindowType())
            return false;
        const QPointF at = static_cast<QMouseEvent *>(event)->globalPosition();
        if (at == m_mouseAt)
            return false;                       // something moved under the mouse, not the mouse
        m_mouseAt = at;
        m_lastInput.restart();
        setDimmed(false);
        return false;
    }
    default:
        return false;
    }
}

// Asks the desktop not to dim or turn off the screen (or lock it) while the
// dashboard is in front, as a video player does, and lets it again. Nothing
// waits for the answer; if it's no longer wanted by the time it comes, it's
// let go straight away.
void ScreenDim::keepScreenOn(bool keep)
{
#ifdef HAVE_QTDBUS
    m_keepScreenOn = keep;
    if (keep && m_cookie == 0 && !m_asking) {
        m_asking = true;
        QDBusMessage call = screenSaverCall("Inhibit");
        call << QString("ReDash360") << QString("The dashboard dims the screen itself");
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *answer) {
            answer->deleteLater();
            m_asking = false;
            const QDBusPendingReply<uint> reply = *answer;
            if (reply.isError())
                return;                         // a desktop without it: it dims as it likes
            if (m_keepScreenOn)
                m_cookie = reply.value();
            else
                letScreenDim(reply.value());
        });
    } else if (!keep && m_cookie != 0) {
        letScreenDim(m_cookie);
        m_cookie = 0;
    }
#else
    Q_UNUSED(keep)
#endif
}