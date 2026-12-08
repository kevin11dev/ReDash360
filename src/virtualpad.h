#pragma once

#include <QString>

// An Xbox 360 controller made out of nothing (Linux's uinput), for a phone
// that has a controller on it (phonecontrollers.cpp): games, Steam and the
// dashboard see it as a wired Xbox 360 controller. It needs the same access
// to /dev/uinput as the controller-as-mouse (60-redash360-uinput.rules).
class VirtualPad
{
public:
    // The buttons, numbered the way a browser numbers them (its "standard"
    // gamepad), which is how the phone sends them
    enum Button {
        A, B, X, Y, LB, RB, LT, RT, View, Menu, LeftStick, RightStick,
        Up, Down, Left, Right, Guide, ButtonCount
    };

    struct State {
        unsigned buttons = 0;           // bit (1 << Button) for each one held down
        double leftX = 0, leftY = 0;    // -1 to 1, right and down are positive
        double rightX = 0, rightY = 0;
        double lt = 0, rt = 0;          // 0 to 1
    };

    VirtualPad() = default;
    ~VirtualPad();

    VirtualPad(const VirtualPad &) = delete;
    VirtualPad &operator=(const VirtualPad &) = delete;

    // Can ReDash360 make one (Linux, and allowed to use /dev/uinput)?
    static bool possible();

    bool open(const QString &name);
    bool isOpen() const { return m_fd >= 0; }

    // Sends what changed since last time, all at once
    void update(const State &state);

    // Everything let go, the sticks centered
    void release() { update(State{}); }

private:
    struct Sent {
        unsigned buttons = 0;
        int axes[6] = {};               // left X, Y, right X, Y, LT, RT, as sent
        int hatX = 0, hatY = 0;
    };

    void send(int type, int code, int value);

    int m_fd = -1;
    Sent m_sent;
};