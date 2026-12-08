#include "virtualpad.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#ifdef Q_OS_LINUX
namespace {

constexpr char Device[] = "/dev/uinput";

// Which Linux button each one is, the way Linux's own Xbox 360 driver (xpad)
// reports them, so everything that knows a 360 controller knows this one.
// LT and RT are axes, and the D-pad is a hat, like xpad's
constexpr int Codes[VirtualPad::ButtonCount] = {
    BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST,   // A, B, X, Y
    BTN_TL, BTN_TR, 0, 0,                       // LB, RB, (LT, RT)
    BTN_SELECT, BTN_START, BTN_THUMBL, BTN_THUMBR,
    0, 0, 0, 0,                                 // (the D-pad)
    BTN_MODE,
};

// The axes, in the order Sent::axes keeps them
constexpr int Axes[6] = { ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ };

int stick(double value)
{
    return int(std::lround(std::clamp(value, -1.0, 1.0) * 32767));
}

int trigger(double value)
{
    return int(std::lround(std::clamp(value, 0.0, 1.0) * 255));
}

}
#endif

VirtualPad::~VirtualPad()
{
#ifdef Q_OS_LINUX
    if (m_fd >= 0) {
        release();
        ioctl(m_fd, UI_DEV_DESTROY);
        ::close(m_fd);
    }
#endif
}

bool VirtualPad::possible()
{
#ifdef Q_OS_LINUX
    return ::access(Device, W_OK) == 0;
#else
    return false;
#endif
}

bool VirtualPad::open(const QString &name)
{
#ifdef Q_OS_LINUX
    if (m_fd >= 0)
        return true;
    const int fd = ::open(Device, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        qWarning("Phone controller: can't open %s (%s)", Device, strerror(errno));
        return false;
    }

    // Exactly the buttons and axes xpad gives a 360 controller, in its order:
    // games that don't look at names count them, and expect these
    bool ok = ioctl(fd, UI_SET_EVBIT, EV_KEY) == 0 && ioctl(fd, UI_SET_EVBIT, EV_ABS) == 0;
    for (int code : Codes) {
        if (code)
            ok = ok && ioctl(fd, UI_SET_KEYBIT, code) == 0;
    }
    const auto axis = [&](int code, int minimum, int maximum, int fuzz, int flat) {
        uinput_abs_setup setup {};
        setup.code = code;
        setup.absinfo.minimum = minimum;
        setup.absinfo.maximum = maximum;
        setup.absinfo.fuzz = fuzz;
        setup.absinfo.flat = flat;
        ok = ok && ioctl(fd, UI_SET_ABSBIT, code) == 0 && ioctl(fd, UI_ABS_SETUP, &setup) == 0;
    };
    axis(ABS_X, -32768, 32767, 16, 128);
    axis(ABS_Y, -32768, 32767, 16, 128);
    axis(ABS_Z, 0, 255, 0, 0);
    axis(ABS_RX, -32768, 32767, 16, 128);
    axis(ABS_RY, -32768, 32767, 16, 128);
    axis(ABS_RZ, 0, 255, 0, 0);
    axis(ABS_HAT0X, -1, 1, 0, 0);
    axis(ABS_HAT0Y, -1, 1, 0, 0);

    // A wired Xbox 360 controller's ids: SDL, Steam and Proton look these up
    uinput_setup setup {};
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x045e;
    setup.id.product = 0x028e;
    setup.id.version = 0x0114;
    std::strncpy(setup.name, name.toUtf8().constData(), UINPUT_MAX_NAME_SIZE - 1);

    ok = ok && ioctl(fd, UI_DEV_SETUP, &setup) == 0 && ioctl(fd, UI_DEV_CREATE) == 0;
    if (!ok) {
        qWarning("Phone controller: can't make the virtual controller (%s)", strerror(errno));
        ::close(fd);
        return false;
    }
    m_fd = fd;
    m_sent = Sent{};
    return true;
#else
    Q_UNUSED(name)
    return false;
#endif
}

void VirtualPad::send(int type, int code, int value)
{
#ifdef Q_OS_LINUX
    input_event event {};
    event.type = type;
    event.code = code;
    event.value = value;
    if (::write(m_fd, &event, sizeof event) != ssize_t(sizeof event))
        return;                                 // Linux's queue is full: this one event is lost
#else
    Q_UNUSED(type) Q_UNUSED(code) Q_UNUSED(value)
#endif
}

void VirtualPad::update(const State &state)
{
#ifdef Q_OS_LINUX
    if (m_fd < 0)
        return;
    bool any = false;

    const unsigned changed = state.buttons ^ m_sent.buttons;
    for (int button = 0; button < ButtonCount; ++button) {
        if (Codes[button] && (changed & (1u << button))) {
            send(EV_KEY, Codes[button], (state.buttons >> button) & 1);
            any = true;
        }
    }

    const int axes[6] = { stick(state.leftX), stick(state.leftY), stick(state.rightX), stick(state.rightY),
                         trigger(state.lt), trigger(state.rt) };
    for (int i = 0; i < 6; ++i) {
        if (axes[i] != m_sent.axes[i]) {
            send(EV_ABS, Axes[i], axes[i]);
            m_sent.axes[i] = axes[i];
            any = true;
        }
    }

    const auto held = [&state](Button button) { return int((state.buttons >> button) & 1); };
    const int hatX = held(Right) - held(Left);
    const int hatY = held(Down) - held(Up);
    if (hatX != m_sent.hatX) {
        send(EV_ABS, ABS_HAT0X, hatX);
        m_sent.hatX = hatX;
        any = true;
    }
    if (hatY != m_sent.hatY) {
        send(EV_ABS, ABS_HAT0Y, hatY);
        m_sent.hatY = hatY;
        any = true;
    }

    m_sent.buttons = state.buttons;
    if (any)
        send(EV_SYN, SYN_REPORT, 0);
#else
    Q_UNUSED(state)
#endif
}