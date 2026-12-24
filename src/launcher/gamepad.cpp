#include "launcher/gamepad.h"
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointer>
#include <QSlider>
#include <SDL3/SDL.h>
#include <array>

namespace airxonix::launcher {
namespace {
bool g_in_use = false;
constexpr int kFast = 16, kIdle = 700; // ms between looks at a controller, or for one
constexpr int kRepeatAfter = 420, kRepeatEvery = 95;

void send_key(QWidget* to, int key, Qt::KeyboardModifiers modifiers = {}) {
    if (!to) return;
    QKeyEvent down(QEvent::KeyPress, key, modifiers), up(QEvent::KeyRelease, key, modifiers);
    const QPointer<QWidget> alive(to);
    QCoreApplication::sendEvent(to, &down);
    if (alive) QCoreApplication::sendEvent(to, &up);
}

unsigned read(SDL_Gamepad* pad) {
    static constexpr std::array<std::pair<SDL_GamepadButton, PadButton>, 8> kButtons{{{SDL_GAMEPAD_BUTTON_DPAD_UP, PadButton::Up}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PadButton::Down}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PadButton::Left}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PadButton::Right},
        {SDL_GAMEPAD_BUTTON_SOUTH, PadButton::Accept}, {SDL_GAMEPAD_BUTTON_EAST, PadButton::Back}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PadButton::PageBefore}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PadButton::PageAfter}}};
    unsigned now = 0;
    for (const auto& [button, meaning] : kButtons) if (SDL_GetGamepadButton(pad, button)) now |= 1u << int(meaning);
    constexpr int kThreshold = 18000;
    const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    if (std::abs(x) > std::abs(y)) { if (std::abs(x) > kThreshold) now |= 1u << int(x < 0 ? PadButton::Left : PadButton::Right); }
    else if (std::abs(y) > kThreshold) now |= 1u << int(y < 0 ? PadButton::Up : PadButton::Down);
    return now;
}
} // namespace

bool GamepadNavigator::in_use() { return g_in_use; }

GamepadNavigator::GamepadNavigator(QObject* parent) : QObject(parent) {
    // SDL has no window here and would otherwise take the launcher for a program in the background.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    ready_ = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    connect(&timer_, &QTimer::timeout, this, &GamepadNavigator::poll);
    if (ready_) timer_.start(kIdle);
}
GamepadNavigator::~GamepadNavigator() {
    if (pad_) SDL_CloseGamepad(pad_);
    if (ready_) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void GamepadNavigator::poll() {
    SDL_UpdateGamepads();
    if (pad_ && !SDL_GamepadConnected(pad_)) { SDL_CloseGamepad(pad_); pad_ = nullptr; }
    if (!pad_) {
        int count = 0;
        if (auto* ids = SDL_GetGamepads(&count)) { if (count > 0) pad_ = SDL_OpenGamepad(ids[0]); SDL_free(ids); }
    }
    // While the game runs the window is hidden: the controller belongs to the game then.
    const bool active = pad_ && QApplication::activeWindow();
    if (const int interval = active ? kFast : kIdle; timer_.interval() != interval) timer_.start(interval);
    const unsigned now = active ? read(pad_) : 0, fresh = now & ~held_;
    const qint64 time = QDateTime::currentMSecsSinceEpoch();
    const unsigned repeating = now & held_ & 0b1111; // directions only
    unsigned act = fresh;
    if (fresh) repeat_at_ = time + kRepeatAfter;
    else if (repeating && time >= repeat_at_) { act = repeating; repeat_at_ = time + kRepeatEvery; }
    held_ = now;
    for (int b = 0; b < 8; ++b) if (act & 1u << b) press(PadButton(b));
}

void GamepadNavigator::press(PadButton button) {
    g_in_use = true;
    if (auto* popup = QApplication::activePopupWidget()) {
        // A menu, or the list of a combo box, whose view takes the keys.
        auto* view = popup->findChild<QAbstractItemView*>();
        auto* target = view ? static_cast<QWidget*>(view) : popup;
        switch (button) {
        case PadButton::Up: return send_key(target, Qt::Key_Up);
        case PadButton::Down: return send_key(target, Qt::Key_Down);
        case PadButton::Accept: return send_key(target, Qt::Key_Return);
        case PadButton::Back: return send_key(target, Qt::Key_Escape);
        default: return;
        }
    }
    auto* focus = QApplication::focusWidget();
    auto* window = QApplication::activeWindow();
    auto* dialog = qobject_cast<QDialog*>(window);
    if (!focus) focus = window;
    if (!focus) return;
    auto* view = qobject_cast<QAbstractItemView*>(focus);
    const auto step = [&](bool forward) { send_key(focus, forward ? Qt::Key_Tab : Qt::Key_Backtab, forward ? Qt::NoModifier : Qt::ShiftModifier); };
    switch (button) {
    case PadButton::Up: case PadButton::Down: {
        const bool down = button == PadButton::Down;
        if (view && view->model()) {
            const int row = view->currentIndex().row(), last = view->model()->rowCount() - 1;
            if (last >= 0 && (row < 0 || (down ? row < last : row > 0))) return send_key(view, down ? Qt::Key_Down : Qt::Key_Up);
        }
        return step(down);
    }
    case PadButton::Left: case PadButton::Right: {
        const bool right = button == PadButton::Right;
        if (qobject_cast<QSlider*>(focus) || qobject_cast<QLineEdit*>(focus) || focus->property("segment").isValid()) return send_key(focus, right ? Qt::Key_Right : Qt::Key_Left);
        if (auto* box = qobject_cast<QComboBox*>(focus); box && !box->property("opens_only").toBool()) return box->setCurrentIndex(std::clamp(box->currentIndex() + (right ? 1 : -1), 0, box->count() - 1));
        if (dialog) return step(right);
        if (right) emit focus_content(); else emit focus_sidebar();
        return;
    }
    case PadButton::Accept:
        if (auto* box = qobject_cast<QComboBox*>(focus)) return box->showPopup();
        if (view) return send_key(view, Qt::Key_Return);
        if (qobject_cast<QAbstractButton*>(focus)) return send_key(focus, Qt::Key_Space);
        return send_key(focus, Qt::Key_Return);
    case PadButton::Back:
        if (dialog) return dialog->reject();
        emit back();
        return;
    case PadButton::PageBefore: case PadButton::PageAfter:
        if (!dialog) emit page_step(button == PadButton::PageAfter ? 1 : -1);
        return;
    }
}
} // namespace airxonix::launcher
