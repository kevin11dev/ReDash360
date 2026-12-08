#include "gamepad.h"
#include "appwindows.h"
#include "launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QKeyEvent>
#include <QPointF>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_LINUX
#include <linux/input-event-codes.h>
#endif

#ifdef HAVE_QTDBUS
#include <QDBusInterface>
#include <QDBusReply>
#endif

namespace {

constexpr int PollIntervalMs = 16;       // check the controllers ~60 times a second
constexpr int RepeatDelayMs = 400;       // hold a direction this long before it repeats
constexpr int RepeatIntervalMs = 120;    // then repeat this often
constexpr int StickDeadzone = 16000;     // ignore small stick movements (range is ±32767)
constexpr int TriggerPressed = 16000;    // a trigger counts as pressed past halfway (range is 0 to 32767)
constexpr int BatteryCheckMs = 15000;    // batteries don't change quickly
constexpr int MaxPlayers = 4;            // the ring of light has four quarters

// Controller as mouse
constexpr double PointerDeadzone = 0.24; // how far a stick moves before it counts (sticks drift a little)
constexpr double PointerSpeed = 1000;    // steps a second, with the left stick pushed all the way
constexpr double ScrollSpeed = 12;       // wheel notches a second, with the right stick pushed all the way
constexpr int GameCheckMs = 1000;        // look for a running game once a second
constexpr int StillHereMs = 20000;       // tell the desktop someone's there at most this often
constexpr int AwakeMs = 60000;           // keep the screen on this long after the controller's last used

// Which key each controller button pretends to be
int keyForButton(Uint8 button)
{
    switch (button) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP:       return Qt::Key_Up;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     return Qt::Key_Down;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     return Qt::Key_Left;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    return Qt::Key_Right;
    case SDL_CONTROLLER_BUTTON_A:             return Qt::Key_Return;
    case SDL_CONTROLLER_BUTTON_B:             return Qt::Key_Escape;
    case SDL_CONTROLLER_BUTTON_X:             return Qt::Key_X;
    case SDL_CONTROLLER_BUTTON_Y:             return Qt::Key_Y;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  return Qt::Key_Q;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return Qt::Key_E;
    case SDL_CONTROLLER_BUTTON_GUIDE:         return Qt::Key_Home;
    case SDL_CONTROLLER_BUTTON_START:         return Qt::Key_Menu;       // keyboard: Done
    case SDL_CONTROLLER_BUTTON_LEFTSTICK:     return Qt::Key_CapsLock;   // keyboard: Caps
    default:                                  return 0;
    }
}

// Send a key press + release to a window, as if typed on a keyboard
void postKey(QWindow *window, int key)
{
    QGuiApplication::postEvent(window, new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier));
    QGuiApplication::postEvent(window, new QKeyEvent(QEvent::KeyRelease, key, Qt::NoModifier));
}

// For a window that doesn't have the keyboard: Qt only hands keys to the one
// that does, so give the key straight to the item inside that would get it,
// then to its parents until one takes it, like Qt does
void giveKey(QWindow *window, int key)
{
    auto *quick = qobject_cast<QQuickWindow *>(window);
    if (!quick)
        return;
    QQuickItem *item = quick->contentItem();            // down to the item with the focus
    while (item && item->isFocusScope() && item->scopedFocusItem())
        item = item->scopedFocusItem();
    for (; item; item = item->parentItem()) {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(item, &press);
        if (press.isAccepted()) {
            QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
            QCoreApplication::sendEvent(item, &release);
            return;
        }
    }
}

bool isDirection(int key)
{
    return key == Qt::Key_Up || key == Qt::Key_Down
           || key == Qt::Key_Left || key == Qt::Key_Right;
}

// A Bluetooth controller's serial is its address ("AA:BB:CC:DD:EE:FF");
// anything else means it isn't one (or SDL can't tell)
QString bluetoothAddress(const char *serial)
{
    static const QRegularExpression address("^([0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}$");
    const QString text = QString::fromUtf8(serial ? serial : "").trimmed();
    return address.match(text).hasMatch() ? text.toUpper().replace('-', ':') : QString();
}

// A phone's controller (phonecontrollers.cpp): SDL calls it an Xbox 360
// controller like any other, but Linux still knows it by the name it was given
bool isPhone(SDL_GameController *controller)
{
#if defined(Q_OS_LINUX) && SDL_VERSION_ATLEAST(2, 24, 0)
    const char *path = SDL_GameControllerPath(controller);         // "/dev/input/event12"
    if (!path)
        return false;
    QFile name("/sys/class/input/" + QFileInfo(QString::fromUtf8(path)).fileName() + "/device/name");
    return name.open(QIODevice::ReadOnly) && name.readAll().startsWith("ReDash360 Phone");
#else
    Q_UNUSED(controller)
    return false;
#endif
}

// Linux keeps many wireless controllers' batteries in /sys/class/power_supply,
// in a folder named after the controller's Bluetooth address
int batteryPercent(const QString &address)
{
#ifdef Q_OS_LINUX
    if (address.isEmpty())
        return -1;
    const QDir supplies("/sys/class/power_supply");
    const QString lowered = address.toLower();
    for (const QString &name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!name.toLower().contains(lowered))
            continue;
        QFile file(supplies.filePath(name + "/capacity"));
        if (file.open(QIODevice::ReadOnly))
            return file.readAll().trimmed().toInt();
    }
#else
    Q_UNUSED(address)
#endif
    return -1;
}

QString batteryLevel(int percent)
{
    return percent >= 70 ? "full" : percent >= 35 ? "medium" : percent >= 10 ? "low" : "empty";
}

// Whose button labels it has: A B X Y, the PlayStation shapes, or Nintendo's
QString controllerType(SDL_GameController *controller)
{
    switch (SDL_GameControllerGetType(controller)) {
    case SDL_CONTROLLER_TYPE_PS3:
    case SDL_CONTROLLER_TYPE_PS4:
    case SDL_CONTROLLER_TYPE_PS5:
        return "playstation";
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
#if SDL_VERSION_ATLEAST(2, 24, 0)
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
#endif
        return "nintendo";
    default:
        return "xbox";
    }
}

QPointF stickSpeed(double x, double y)
{
    const double distance = std::hypot(x, y);
    if (distance <= PointerDeadzone)
        return {};
    const double amount = std::min(1.0, (distance - PointerDeadzone) / (1.0 - PointerDeadzone));
    const double scale = amount * amount / distance;
    return { x * scale, y * scale };
}

double axis(SDL_GameController *controller, SDL_GameControllerAxis which)
{
    return std::clamp(SDL_GameControllerGetAxis(controller, which) / 32767.0, -1.0, 1.0);
}

int mouseCodeForButton(Uint8 button)
{
#ifdef Q_OS_LINUX
    switch (button) {
    case SDL_CONTROLLER_BUTTON_A:          return BTN_LEFT;     // hold to drag
    case SDL_CONTROLLER_BUTTON_X:          return BTN_RIGHT;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return BTN_MIDDLE;   // e.g. a link in a new tab
    case SDL_CONTROLLER_BUTTON_B:          return KEY_ESC;
    case SDL_CONTROLLER_BUTTON_START:      return KEY_ENTER;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:    return KEY_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  return KEY_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  return KEY_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return KEY_RIGHT;
    }
#else
    Q_UNUSED(button)
#endif
    return 0;
}

} // namespace

Gamepad *Gamepad::s_instance = nullptr;

Gamepad::Gamepad(QObject *parent)
    : QObject(parent)
{
    s_instance = this;

    // Leave Ctrl+C to Qt instead of SDL, and keep reading the controller
    // without an SDL window (we check our own window's focus in sendKey)
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");

    // Name the face buttons by where they are, not what's printed on them:
    // A is always the bottom one (on a Nintendo controller too, where it
    // says B), so it's always Select, and Test Controller lights the right one
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");

    m_mouseEnabled = QSettings().value("controller/mouse", true).toBool();
    m_mousePossible = VirtualInput::possible();
    if (!m_mousePossible)
        qInfo("Controller as mouse: not available (restart once after installing ReDash360 to turn it on)");
    m_frame.start();

    if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0) {
        qWarning("Gamepad: SDL_Init failed: %s", SDL_GetError());
        return;
    }

    connect(&m_timer, &QTimer::timeout, this, &Gamepad::poll);
    m_timer.start(PollIntervalMs);

    connect(&m_batteryTimer, &QTimer::timeout, this, [this] {
        readBatteries();
        updateList();
    });
    m_batteryTimer.start(BatteryCheckMs);

    // A minute after the controller was last used in a game: the screen can
    // turn off again (see keepAwake)
    m_awake.setSingleShot(true);
    connect(&m_awake, &QTimer::timeout, this, [this] {
#ifdef HAVE_QTDBUS
        QDBusInterface saver("org.freedesktop.ScreenSaver", "/ScreenSaver", "org.freedesktop.ScreenSaver");
        saver.call("UnInhibit", m_awakeCookie);
#endif
        m_awakeCookie = 0;
    });
}

Gamepad::~Gamepad()
{
    for (const Pad &pad : std::as_const(m_pads))
        SDL_GameControllerClose(pad.controller);
    SDL_Quit();
    if (s_instance == this)
        s_instance = nullptr;
}

Gamepad *Gamepad::create(QQmlEngine *, QJSEngine *engine)
{
    engine->setObjectOwnership(s_instance, QJSEngine::CppOwnership);    // main() owns it
    return s_instance;
}

void Gamepad::setCaptured(bool captured)
{
    if (captured == m_captured)
        return;
    m_captured = captured;
    stopHold(m_heldKey);                        // nothing keeps repeating behind the tester
    emit capturedChanged();
}

void Gamepad::poll()
{
    updateMouseMode();

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_CONTROLLERDEVICEADDED:
            // Also sent at startup for controllers that are already plugged in
            open(event.cdevice.which);
            break;

        case SDL_CONTROLLERDEVICEREMOVED:
            close(event.cdevice.which);
            break;

        case SDL_CONTROLLERBUTTONDOWN: {
            setLastUsed(event.cbutton.which);
            stillHere();
            if (m_captured)
                break;
            const Uint8 button = event.cbutton.button;
            // View: in the mouse mode, the app gets the controller; press it
            // again (or in an app that reads the controller itself), the mouse
            if (button == SDL_CONTROLLER_BUTTON_BACK) {
                if (m_mouseMode) {
                    pauseMouse(event.cbutton.which);
                    break;
                }
                const bool ours = (m_window && m_window->isActive()) || (m_overlay && m_overlay->isVisible());
                if (!ours && (m_mousePaused || m_appHasController) && !m_gameRunning && m_mouseEnabled && m_mousePossible) {
                    wantMouse(event.cbutton.which);
                    break;
                }
            }
            // Working the mouse: every button but the Xbox button is the mouse's or a key
            if (m_mouseMode && button != SDL_CONTROLLER_BUTTON_GUIDE) {
                mouseButton(button, true);
                break;
            }
            const int key = keyForButton(button);
            if (isDirection(key))
                startHold(key);
            else if (key)
                sendKey(key);
            break;
        }

        case SDL_CONTROLLERAXISMOTION:
            if (std::abs(event.caxis.value) > StickDeadzone)
                stillHere();
            break;

        case SDL_CONTROLLERBUTTONUP:
            if (m_mouseMode)
                mouseButton(event.cbutton.button, false);
            stopHold(keyForButton(event.cbutton.button));
            break;
        }
    }

    const double seconds = std::min<qint64>(m_frame.restart(), 50) / 1000.0;
    if (!m_pads.isEmpty()) {
        if (m_mouseMode)
            moveMouse(seconds);
        else
            handleSticks();
        handleTriggers();
    }

    // Repeat the held direction
    if (m_heldKey && m_heldFor.elapsed() >= m_nextRepeatAt) {
        sendKey(m_heldKey);
        m_nextRepeatAt += RepeatIntervalMs;
    }
}

void Gamepad::open(int deviceIndex)
{
    SDL_GameController *controller = SDL_GameControllerOpen(deviceIndex);
    if (!controller) {
        qWarning("Gamepad: can't open a controller that connected: %s", SDL_GetError());
        return;
    }
    const SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller));
    if (m_pads.contains(id)) {                  // already open: SDL counts opens, so even it out
        SDL_GameControllerClose(controller);
        return;
    }

    // The lowest free player number, like a 360 handing out quarters of the ring
    int player = 0;
    for (int number = 1; number <= MaxPlayers && !player; ++number) {
        const bool taken = std::any_of(m_pads.cbegin(), m_pads.cend(),
                                       [number](const Pad &pad) { return pad.player == number; });
        if (!taken)
            player = number;
    }

    Pad pad;
    pad.controller = controller;
    const char *name = SDL_GameControllerName(controller);
    pad.name = name ? QString::fromUtf8(name) : QStringLiteral("Controller");
    pad.type = controllerType(controller);
    pad.player = player;
    pad.address = bluetoothAddress(SDL_GameControllerGetSerial(controller));
    pad.phone = isPhone(controller);
    if (pad.phone)
        pad.name = QStringLiteral("Phone Controller");
    SDL_GameControllerSetPlayerIndex(controller, player - 1);   // lights its LEDs, where it has them
    m_pads.insert(id, pad);
    qInfo("Gamepad: opened %s as player %d", qPrintable(pad.name), player);

    if (m_lastUsed < 0)
        setLastUsed(id);
    readBatteries();
    updateList();

    // The virtual device, ready before it's needed (see stillHere): a device
    // the desktop has only just found can miss its first key
    if (m_mousePossible)
        m_mouse.open();
}

void Gamepad::close(SDL_JoystickID id)
{
    const auto it = m_pads.find(id);
    if (it == m_pads.end())
        return;
    qInfo("Gamepad: %s disconnected", qPrintable(it->name));
    SDL_GameControllerClose(it->controller);
    m_pads.erase(it);

    if (m_pads.isEmpty()) {
        m_heldKey = 0;
        m_stickKey = 0;
    }
    if (m_lastUsed == id)
        setLastUsed(m_pads.isEmpty() ? -1 : m_pads.cbegin().key());
    updateList();
}

void Gamepad::lookAgain()
{
    qInfo("Gamepad: a controller connected that SDL missed, so looking for controllers again");
    for (const Pad &pad : std::as_const(m_pads))
        SDL_GameControllerClose(pad.controller);
    m_pads.clear();
    m_heldKey = 0;
    m_stickKey = 0;
    setLastUsed(-1);
    updateList();

    // As at start: SDL finds every controller there, and says so (SDL_CONTROLLERDEVICEADDED)
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
        qWarning("Gamepad: SDL_InitSubSystem failed: %s", SDL_GetError());
}

// How full each controller's battery is: SDL knows for many controllers,
// Linux's own battery readings help with the rest
void Gamepad::readBatteries()
{
    for (Pad &pad : m_pads) {
        const SDL_JoystickPowerLevel level = SDL_JoystickCurrentPowerLevel(SDL_GameControllerGetJoystick(pad.controller));
        pad.wired = level == SDL_JOYSTICK_POWER_WIRED;
        pad.percent = pad.wired ? -1 : batteryPercent(pad.address);
        if (pad.percent >= 0)
            pad.battery = batteryLevel(pad.percent);
        else if (level == SDL_JOYSTICK_POWER_FULL || level == SDL_JOYSTICK_POWER_MAX)
            pad.battery = "full";
        else if (level == SDL_JOYSTICK_POWER_MEDIUM)
            pad.battery = "medium";
        else if (level == SDL_JOYSTICK_POWER_LOW)
            pad.battery = "low";
        else if (level == SDL_JOYSTICK_POWER_EMPTY)
            pad.battery = "empty";
        else
            pad.battery.clear();

        // Say so once when it runs low, and again only after it's been charged
        const bool low = pad.battery == "low" || pad.battery == "empty";
        if (low && !pad.warned)
            emit batteryLow(pad.name, pad.player);
        if (pad.battery == "full" || pad.battery == "medium" || pad.wired)
            pad.warned = false;
        else if (low)
            pad.warned = true;
    }
}

void Gamepad::updateList()
{
    QVariantList list;
    for (auto it = m_pads.cbegin(); it != m_pads.cend(); ++it) {
        const Pad &pad = it.value();
        list << QVariantMap {
            { "id", it.key() },
            { "name", pad.name },
            { "type", pad.type },
            { "player", pad.player },
            { "battery", pad.battery },
            { "percent", pad.percent },
            { "wired", pad.wired },
            { "bluetooth", !pad.address.isEmpty() },
            { "phone", pad.phone },
            };
    }
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        const int x = a.toMap()["player"].toInt(), y = b.toMap()["player"].toInt();
        return (x ? x : 99) < (y ? y : 99);     // players without a number go last
    });
    if (list != m_list) {
        m_list = list;
        emit controllersChanged();
    }
}

QVariantMap Gamepad::state(int id) const
{
    const auto it = m_pads.constFind(id);
    if (it == m_pads.cend())
        return {};
    SDL_GameController *c = it->controller;
    const auto down = [c](SDL_GameControllerButton button) {
        return SDL_GameControllerGetButton(c, button) == 1;
    };
    const auto axis = [c](SDL_GameControllerAxis which) {
        return std::clamp(SDL_GameControllerGetAxis(c, which) / 32767.0, -1.0, 1.0);
    };
    return {
        { "buttons", QVariantMap {
                        { "a", down(SDL_CONTROLLER_BUTTON_A) },
                        { "b", down(SDL_CONTROLLER_BUTTON_B) },
                        { "x", down(SDL_CONTROLLER_BUTTON_X) },
                        { "y", down(SDL_CONTROLLER_BUTTON_Y) },
                        { "back", down(SDL_CONTROLLER_BUTTON_BACK) },
                        { "guide", down(SDL_CONTROLLER_BUTTON_GUIDE) },
                        { "start", down(SDL_CONTROLLER_BUTTON_START) },
                        { "leftStick", down(SDL_CONTROLLER_BUTTON_LEFTSTICK) },
                        { "rightStick", down(SDL_CONTROLLER_BUTTON_RIGHTSTICK) },
                        { "lb", down(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) },
                        { "rb", down(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) },
                        { "up", down(SDL_CONTROLLER_BUTTON_DPAD_UP) },
                        { "down", down(SDL_CONTROLLER_BUTTON_DPAD_DOWN) },
                        { "left", down(SDL_CONTROLLER_BUTTON_DPAD_LEFT) },
                        { "right", down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) },
                        } },
        { "leftX", axis(SDL_CONTROLLER_AXIS_LEFTX) },
        { "leftY", axis(SDL_CONTROLLER_AXIS_LEFTY) },
        { "rightX", axis(SDL_CONTROLLER_AXIS_RIGHTX) },
        { "rightY", axis(SDL_CONTROLLER_AXIS_RIGHTY) },
        { "lt", axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) },
        { "rt", axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) },
        };
}

void Gamepad::vibrate(int id)
{
    const auto it = m_pads.constFind(id);
    if (it != m_pads.cend())
        SDL_GameControllerRumble(it->controller, 0xC000, 0xFFFF, 700);
}

bool Gamepad::turnOff(int id)
{
    const auto it = m_pads.constFind(id);
    if (it == m_pads.cend() || it->address.isEmpty())
        return false;
    return QProcess::startDetached("bluetoothctl", { "disconnect", it->address });
}

// Turn the left sticks into the same arrow keys as the d-pad: whichever
// controller's stick is pushed furthest
void Gamepad::handleSticks()
{
    int key = 0;
    int furthest = StickDeadzone;
    if (!m_captured) {
        for (const Pad &pad : std::as_const(m_pads)) {
            const int x = SDL_GameControllerGetAxis(pad.controller, SDL_CONTROLLER_AXIS_LEFTX);
            const int y = SDL_GameControllerGetAxis(pad.controller, SDL_CONTROLLER_AXIS_LEFTY);
            if (qAbs(x) > qAbs(y) && qAbs(x) > furthest) {
                key = x < 0 ? Qt::Key_Left : Qt::Key_Right;
                furthest = qAbs(x);
            } else if (qAbs(y) >= qAbs(x) && qAbs(y) > furthest) {
                key = y < 0 ? Qt::Key_Up : Qt::Key_Down;
                furthest = qAbs(y);
            }
        }
    }

    if (key == m_stickKey)
        return;
    stopHold(m_stickKey);
    m_stickKey = key;
    if (key)
        startHold(key);
}

void Gamepad::handleTriggers()
{
    bool left = false;
    bool right = false;
    for (const Pad &pad : std::as_const(m_pads)) {
        left = left || SDL_GameControllerGetAxis(pad.controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TriggerPressed;
        right = right || SDL_GameControllerGetAxis(pad.controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TriggerPressed;
    }
    if (m_mouseMode) {
#ifdef Q_OS_LINUX
        // Held down like the keys, so holding one keeps going a page at a time
        m_mouse.press(KEY_PAGEUP, left);
        m_mouse.press(KEY_PAGEDOWN, right);
#endif
    } else {
        if (left && !m_leftTrigger && !m_captured)
            sendKey(Qt::Key_PageUp);
        if (right && !m_rightTrigger && !m_captured)
            sendKey(Qt::Key_PageDown);
    }
    m_leftTrigger = left;
    m_rightTrigger = right;
}

void Gamepad::startHold(int key)
{
    sendKey(key);
    m_heldKey = key;
    m_heldFor.restart();
    m_nextRepeatAt = RepeatDelayMs;
}

void Gamepad::stopHold(int key)
{
    if (key && key == m_heldKey)
        m_heldKey = 0;
}

void Gamepad::setLastUsed(int id)
{
    if (id == m_lastUsed)
        return;
    m_lastUsed = id;
    emit lastUsedChanged();
}

void Gamepad::sendKey(int key)
{
    // While the Guide is open over a game, the controller drives the Guide
    if (m_overlay && m_overlay->isVisible()) {
        if (m_overlay->isActive()) {
            postKey(m_overlay, key);
            return;
        }
        // The app behind took the keyboard: Steam does, when the Xbox button
        // brings it to the front. Ask for it back, and drive the Guide anyway.
        m_overlay->requestActivate();
        if (key == Qt::Key_Home)
            QMetaObject::invokeMethod(m_overlay, "closeGuide");
        else
            giveKey(m_overlay, key);
        return;
    }

    // The dashboard, while it's the window in front
    if (m_window && m_window->isActive()) {
        postKey(m_window, key);
        return;
    }

    // Something else is in front (a game): only the Xbox button does
    // anything, and it opens the Guide over it
    if (key == Qt::Key_Home && m_overlay)
        QMetaObject::invokeMethod(m_overlay, "openGuide");
}

void Gamepad::setMouseEnabled(bool enabled)
{
    if (enabled == m_mouseEnabled)
        return;
    m_mouseEnabled = enabled;
    QSettings().setValue("controller/mouse", enabled);
    emit mouseEnabledChanged();
}

void Gamepad::updateMouseMode()
{
    const bool dashboard = m_window && m_window->isActive();
    const bool guide = m_overlay && m_overlay->isVisible();
    if (dashboard || guide) {
        m_mousePaused = false;                  // what View asked for lasts until here
        m_mouseWanted = false;
        setMouseMode(false);
        return;
    }
    if (!m_mouseEnabled || !m_mousePossible || m_mousePaused || m_pads.isEmpty()) {
        setMouseMode(false);
        return;
    }
    // Another window in front (Plasma says so straight away): look now
    if (AppWindows::frontChanges() != m_frontChanges) {
        m_frontChanges = AppWindows::frontChanges();
        m_gameCheck.invalidate();
    }
    // Is a game running, or does the app in front read the controller itself
    // (Steam's Big Picture, an app's TV mode)? Then the controller is theirs,
    // or every press would count twice. Only looked at once a second, as it
    // reads /proc.
    if (!m_gameCheck.isValid() || m_gameCheck.elapsed() >= GameCheckMs) {
        const qint64 front = AppWindows::frontApp();
        // A game: one running anywhere that Steam or Proton runs, or the one
        // in front, started by a launcher (Heroic, Lutris, RecompLauncher...
        // native Linux games too)
        m_gameRunning = Launcher::gameRunning() || Launcher::isGameProcess(front);
        if (front != m_front) {
            m_front = front;
            m_mouseWanted = false;              // View's "the mouse after all" was for the last one
        }
        // A fullscreen window in front is almost always a game, however it
        // was started, so it gets the controller too (View still gives you
        // the mouse there). Which window is in front isn't known (not Plasma
        // or Hyprland): any streaming app or emulator that's running has it
        const bool has = front > 0 ? (AppWindows::frontFullScreen() || Launcher::readsController(front))
                                   : Launcher::playerRunning();
        if (has != m_appHasController)
            qInfo("Controller as mouse: %s", has ? "the app in front reads the controller itself, so it has it"
                                                 : "the app in front doesn't read the controller");
        m_appHasController = has;
        m_gameCheck.restart();
    }
    setMouseMode(!m_gameRunning && (!m_appHasController || m_mouseWanted));
}

void Gamepad::setMouseMode(bool on)
{
    if (on == m_mouseMode)
        return;
    if (on && !m_mouse.open())
        return;                                 // it said why, once
    m_mouseMode = on;

    // Nothing carries over between the two: no direction left repeating, no
    // key or button left held down, no half a step
    m_heldKey = 0;
    m_stickKey = 0;
    m_switching = false;
    m_mouse.releaseAll();
    m_moveRestX = m_moveRestY = m_scrollRestV = m_scrollRestH = 0;
    if (!on)
        m_cursor.hide();                        // your own cursor again
    qInfo("Controller as mouse: %s", on ? "on" : "off");
}

void Gamepad::mouseButton(Uint8 button, bool down)
{
#ifdef Q_OS_LINUX
    switch (button) {
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
        // Alt stays down while LB is, like holding Alt on a keyboard: one
        // press goes back to the last window, holding it shows them all
        m_switching = down;
        if (down) {
            m_mouse.press(KEY_LEFTALT, true);
            m_mouse.tap(KEY_TAB);
        } else {
            m_mouse.press(KEY_LEFTALT, false);
        }
        return;

    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
        if (!down)
            return;
        if (m_switching) {
            m_mouse.tap(KEY_TAB);               // the next window along
        } else {
            m_mouse.press(KEY_LEFTMETA, true);
            m_mouse.tap(KEY_W);
            m_mouse.press(KEY_LEFTMETA, false);
        }
        return;
    }
#endif
    if (const int code = mouseCodeForButton(button))
        m_mouse.press(code, down);
}

void Gamepad::moveMouse(double seconds)
{
    // Every controller's sticks add up, so any of them works
    QPointF pointer;
    QPointF wheel;
    for (const Pad &pad : std::as_const(m_pads)) {
        pointer += stickSpeed(axis(pad.controller, SDL_CONTROLLER_AXIS_LEFTX),
                              axis(pad.controller, SDL_CONTROLLER_AXIS_LEFTY));
        wheel += stickSpeed(axis(pad.controller, SDL_CONTROLLER_AXIS_RIGHTX),
                            axis(pad.controller, SDL_CONTROLLER_AXIS_RIGHTY));
    }

    // Whole steps now, and the parts left over next time, so slow is smooth too
    m_moveRestX += pointer.x() * PointerSpeed * seconds;
    m_moveRestY += pointer.y() * PointerSpeed * seconds;
    const int dx = int(m_moveRestX);
    const int dy = int(m_moveRestY);
    m_moveRestX -= dx;
    m_moveRestY -= dy;
    m_mouse.move(dx, dy);

    // Up on the stick scrolls up, the way a wheel does
    m_scrollRestV += -wheel.y() * ScrollSpeed * 120 * seconds;
    m_scrollRestH += wheel.x() * ScrollSpeed * 120 * seconds;
    const int vertical = int(m_scrollRestV);
    const int horizontal = int(m_scrollRestH);
    m_scrollRestV -= vertical;
    m_scrollRestH -= horizontal;
    m_mouse.scroll(vertical, horizontal);

    // Moving the pointer: the big ring instead of the small arrow
    if (dx || dy || vertical || horizontal)
        m_cursor.moved();
}

// Plasma and Hyprland dim the screen, turn it off and put the PC to sleep
// when nobody has used it for a while, and they only count keyboards, mice
// and touchpads, not controllers. So while you use the controller, the
// virtual device tells them someone's there, with a key nothing uses (at most
// every 20 seconds). That wakes a screen that's gone dark too. Not needed for
// the mouse mode, which is the virtual device already, and not in a game,
// which keeps the screen on itself (and could take the key for "press any key").
void Gamepad::stillHere()
{
#ifdef Q_OS_LINUX
    const bool ours = (m_window && m_window->isActive()) || (m_overlay && m_overlay->isVisible());
    if (!ours && m_mouseMode)
        return;
    if (!ours && (m_gameRunning || m_appHasController)) {
        keepAwake();
        return;
    }
    if (m_stillHere.isValid() && m_stillHere.elapsed() < StillHereMs)
        return;
    if (!m_mousePossible || !m_mouse.open())
        return;
    m_stillHere.start();
    m_mouse.tap(KEY_UNKNOWN);
#endif
}

// View: the app in front reads the controller itself (a game launcher, Kodi,
// Steam's Big Picture), so leave it alone until the dashboard or the Guide is
// back. A short buzz says so.
// A game, or an app that reads the controller itself, gets no keys from us
// (it could take one for "press any key", or for typing). Instead the desktop's
// asked to keep the screen on while the controller's in use, until a minute
// after it was last used.
void Gamepad::keepAwake()
{
#ifdef HAVE_QTDBUS
    if (m_awakeCookie == 0) {
        QDBusInterface saver("org.freedesktop.ScreenSaver", "/ScreenSaver", "org.freedesktop.ScreenSaver");
        const QDBusReply<uint> cookie = saver.call("Inhibit", QString("ReDash360"), QString("Playing with a controller"));
        if (!cookie.isValid())
            return;
        m_awakeCookie = cookie.value();
    }
    m_awake.start(AwakeMs);
#endif
}

void Gamepad::pauseMouse(SDL_JoystickID id)
{
    m_mousePaused = true;
    m_mouseWanted = false;
    setMouseMode(false);
    buzz(id);
}

// View again, or View in an app that reads the controller itself: the
// controller works the mouse after all, until the dashboard or the Guide is
// back, or another app comes to the front. A short buzz says so.
void Gamepad::wantMouse(SDL_JoystickID id)
{
    m_mousePaused = false;
    m_mouseWanted = true;
    setMouseMode(true);
    buzz(id);
}

void Gamepad::buzz(SDL_JoystickID id)
{
    const auto it = m_pads.constFind(id);
    if (it != m_pads.cend())
        SDL_GameControllerRumble(it->controller, 0x6000, 0x6000, 150);
}