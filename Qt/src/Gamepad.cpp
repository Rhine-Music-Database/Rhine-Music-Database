#include "Gamepad.h"

Gamepad::Gamepad(QObject *parent) : QObject(parent) {}

void Gamepad::setEnabled(bool enabled) {
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (!enabled) {
        m_foreground = false;
        reset();
    }
}

QString Gamepad::name(Button button) {
    switch (button) {
    case Up:
        return QStringLiteral("up");
    case Down:
        return QStringLiteral("down");
    case Left:
        return QStringLiteral("left");
    case Right:
        return QStringLiteral("right");
    case A:
        return QStringLiteral("a");
    case B:
        return QStringLiteral("b");
    case Select:
        return QStringLiteral("select");
    case Start:
        return QStringLiteral("start");
    case LB:
        return QStringLiteral("lb");
    case RB:
        return QStringLiteral("rb");
    case LT:
        return QStringLiteral("lt");
    case RT:
        return QStringLiteral("rt");
    case LS:
        return QStringLiteral("ls");
    case RS:
        return QStringLiteral("rs");
    case ButtonCount:
        break;
    }
    return {};
}

void Gamepad::reset() {
    for (auto &held : m_held) {
        held = false;
    }
    for (auto &next : m_nextRepeat) {
        next = 0;
    }
}

void Gamepad::update(Button button, bool down, qint64 now, qint64 initialDelay, qint64 repeatInterval) {
    const auto index = int(button);
    if (!down) {
        m_held[index] = false;
        m_nextRepeat[index] = 0;
        return;
    }
    if (!m_held[index]) {
        m_held[index] = true;
        m_nextRepeat[index] = initialDelay > 0 ? now + initialDelay : 0;
        emit pressed(name(button));
        return;
    }
    if (repeatInterval > 0 && m_nextRepeat[index] != 0 && now >= m_nextRepeat[index]) {
        m_nextRepeat[index] = now + repeatInterval;
        emit pressed(name(button));
    }
}

void Gamepad::poll() {
    // Gamepad polling is currently platform-specific and disabled on supported targets.
}
