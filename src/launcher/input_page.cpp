#include <QCoreApplication>
#include <QKeyEvent>
#include <SDL3/SDL_gamepad.h>
#include "launcher/pages.h"

namespace airxonix::launcher {
namespace {
struct P { Q_DECLARE_TR_FUNCTIONS(InputPage) };

struct Key { int qt, vk; };
constexpr Key kKeys[] = {
    {Qt::Key_Left, 0x25}, {Qt::Key_Up, 0x26}, {Qt::Key_Right, 0x27}, {Qt::Key_Down, 0x28}, {Qt::Key_Backspace, 0x08}, {Qt::Key_Tab, 0x09}, {Qt::Key_Return, 0x0D}, {Qt::Key_Shift, 0x10}, {Qt::Key_Control, 0x11}, {Qt::Key_Alt, 0x12},
    {Qt::Key_CapsLock, 0x14}, {Qt::Key_Space, 0x20}, {Qt::Key_PageUp, 0x21}, {Qt::Key_PageDown, 0x22}, {Qt::Key_End, 0x23}, {Qt::Key_Home, 0x24}, {Qt::Key_Insert, 0x2D}, {Qt::Key_Delete, 0x2E},
    {Qt::Key_Semicolon, 0xBA}, {Qt::Key_Equal, 0xBB}, {Qt::Key_Comma, 0xBC}, {Qt::Key_Minus, 0xBD}, {Qt::Key_Period, 0xBE}, {Qt::Key_Slash, 0xBF}, {Qt::Key_QuoteLeft, 0xC0}, {Qt::Key_BracketLeft, 0xDB}, {Qt::Key_Backslash, 0xDC}, {Qt::Key_BracketRight, 0xDD}, {Qt::Key_Apostrophe, 0xDE}};
constexpr Key kPad[] = {{Qt::Key_Left, 0x64}, {Qt::Key_Up, 0x68}, {Qt::Key_Right, 0x66}, {Qt::Key_Down, 0x62}, {Qt::Key_Home, 0x67}, {Qt::Key_End, 0x61}, {Qt::Key_PageUp, 0x69}, {Qt::Key_PageDown, 0x63}, {Qt::Key_Clear, 0x65}, {Qt::Key_Insert, 0x60}, {Qt::Key_Delete, 0x6E},
    {Qt::Key_Asterisk, 0x6A}, {Qt::Key_Plus, 0x6B}, {Qt::Key_Minus, 0x6D}, {Qt::Key_Period, 0x6E}, {Qt::Key_Comma, 0x6E}, {Qt::Key_Slash, 0x6F}};

// Shows a key; after a click the next key pressed replaces it. Escape and losing the focus cancel.
class KeyButton : public QPushButton {
public:
    KeyButton(Context& context, Field<int> f) : context_(context), field_(f) {
        setAutoDefault(true);
        setMinimumWidth(170);
        connect(this, &QPushButton::clicked, this, [this] { listen(true); });
        follow(context, this, [this] { show_key(); });
    }
protected:
    bool event(QEvent* e) override {
        if (listening_ && (e->type() == QEvent::KeyPress || e->type() == QEvent::ShortcutOverride)) {
            auto* k = static_cast<QKeyEvent*>(e); // before Tab moves the focus and Space clicks
            e->accept();
            if (e->type() == QEvent::ShortcutOverride || k->isAutoRepeat()) return true;
            if (k->key() == Qt::Key_Escape) listen(false);
            else if (const int vk = virtual_key(k->key(), k->modifiers())) {
                field_.write(context_, vk);
                swallow_release_ = true;
                listen(false);
            }
            return true;
        }
        if (e->type() == QEvent::KeyRelease && (listening_ || std::exchange(swallow_release_, false))) return true;
        return QPushButton::event(e);
    }
    void focusOutEvent(QFocusEvent* e) override { listen(false); QPushButton::focusOutEvent(e); }
private:
    void listen(bool on) { listening_ = on; setProperty("primary", on); repolish(this); show_key(); }
    void show_key() { setText(listening_ ? P::tr("Press a key…") : virtual_key_name(field_.read(context_.settings.get()))); }
    Context& context_;
    Field<int> field_;
    bool listening_ = false, swallow_release_ = false;
};

QString pad_button_name(int b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return P::tr("A / Cross (lower button)");
    case SDL_GAMEPAD_BUTTON_EAST: return P::tr("B / Circle (right button)");
    case SDL_GAMEPAD_BUTTON_WEST: return P::tr("X / Square (left button)");
    case SDL_GAMEPAD_BUTTON_NORTH: return P::tr("Y / Triangle (upper button)");
    case SDL_GAMEPAD_BUTTON_BACK: return P::tr("View / Select");
    case SDL_GAMEPAD_BUTTON_START: return P::tr("Menu / Start");
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return P::tr("Press left stick");
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return P::tr("Press right stick");
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return P::tr("Left shoulder");
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return P::tr("Right shoulder");
    default: return P::tr("Button %1").arg(b);
    }
}
Choice* bind_pad(Context& context, int Settings::* member) {
    std::vector<Option<int>> options;
    for (const int b : {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}) options.push_back({pad_button_name(b), b});
    return bind_choice<int>(context, field(member), options, [](const int& b) { return pad_button_name(b); });
}
} // namespace

int virtual_key(int key, Qt::KeyboardModifiers modifiers) {
    if (key == Qt::Key_Enter) return 0x0D;
    if (modifiers & Qt::KeypadModifier && !(key >= Qt::Key_Left && key <= Qt::Key_Down)) { // the arrow keys carry the flag on some systems
        if (key >= Qt::Key_0 && key <= Qt::Key_9) return 0x60 + (key - Qt::Key_0);
        for (const auto& k : kPad) if (k.qt == key) return k.vk;
    }
    if ((key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9)) return key; // the same codes
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) return 0x70 + (key - Qt::Key_F1);
    for (const auto& k : kKeys) if (k.qt == key) return k.vk;
    return 0;
}
QString virtual_key_name(int vk) {
    switch (vk) {
    case 0x25: return P::tr("Arrow left");
    case 0x26: return P::tr("Arrow up");
    case 0x27: return P::tr("Arrow right");
    case 0x28: return P::tr("Arrow down");
    case 0x0D: return P::tr("Enter");
    case 0x20: return P::tr("Space");
    case 0x10: return P::tr("Shift");
    case 0x11: return P::tr("Ctrl");
    case 0x12: return P::tr("Alt");
    default: break;
    }
    if (vk >= 0x60 && vk <= 0x69) return P::tr("Keypad %1").arg(vk - 0x60);
    if (vk >= 0x6A && vk <= 0x6F) return P::tr("Keypad %1").arg(QChar("*+,-./"[vk - 0x6A]));
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return QChar(vk);
    if (vk >= 0x70 && vk <= 0x7B) return QString("F%1").arg(vk - 0x6F);
    for (const auto& k : kKeys) if (k.vk == vk) return QKeySequence(k.qt).toString(QKeySequence::NativeText);
    return P::tr("Key %1").arg(vk);
}

QWidget* make_input_page(Context& context) {
    auto* page = new Page(P::tr("Input"));
    auto* keys = new Card(P::tr("Keyboard"));
    for (const auto& [title, name, member] : {std::tuple{P::tr("Forward"), "key_up", &Settings::key_up}, {P::tr("Backward"), "key_down", &Settings::key_down}, {P::tr("Turn left"), "key_left", &Settings::key_left}, {P::tr("Turn right"), "key_right", &Settings::key_right}}) {
        auto* b = new KeyButton(context, field(member));
        b->setObjectName(name);
        keys->add_row(title, {}, b);
    }
    keys->add_row(P::tr("Also use W A S D"), P::tr("In addition to the keys above and the second set in the game's own options."), bind_toggle(context, field(&Settings::wasd)));
    auto* defaults = button(P::tr("Arrow keys"));
    defaults->setObjectName("default_keys");
    QObject::connect(defaults, &QPushButton::clicked, defaults, [&context] { context.settings.change([](Settings& s) { const Settings d; s.key_up = d.key_up; s.key_down = d.key_down; s.key_left = d.key_left; s.key_right = d.key_right; }); });
    keys->add_row(P::tr("Back to the standard"), {}, defaults);
    page->body->addWidget(keys);

    auto* mouse = new Card(P::tr("Mouse"));
    mouse->add_row(P::tr("Steer with the mouse"), {}, bind_toggle(context, field(&Settings::mouse_steering)));
    auto* speed = bind_slider(context, field(&Settings::mouse_sensitivity), 100, 10, 400, 10, percent_format());
    enable_when(context, speed, [](const Settings& s) { return s.mouse_steering; });
    mouse->add_row(P::tr("Mouse sensitivity"), {}, speed);
    page->body->addWidget(mouse);

    auto* pad = new Card(P::tr("Controller"));
    pad->add_row(P::tr("Confirm"), {}, bind_pad(context, &Settings::pad_accept));
    pad->add_row(P::tr("Back"), {}, bind_pad(context, &Settings::pad_back));
    pad->add_row(P::tr("Pause"), {}, bind_pad(context, &Settings::pad_pause));
    pad->add_row(P::tr("Dead zone"), P::tr("How far the stick moves before the snake reacts. Raise it if the snake turns by itself."), bind_slider(context, field(&Settings::pad_dead_zone), 100, 0, 90, 5, percent_format()));
    pad->add_row(P::tr("Stick directions"), P::tr("Free follows the stick exactly."), bind_choice(context, field(&Settings::pad_directions), {{P::tr("Free"), 0}, {P::tr("8 directions"), 8}, {P::tr("4 directions"), 4}}));
    pad->add_row(P::tr("Vibration"), {}, bind_toggle(context, field(&Settings::rumble)));
    page->body->addWidget(pad);

    auto* timing = new Card(P::tr("Timing"));
    timing->add_row(P::tr("Keep short taps"), P::tr("Holds a very short key press at least this long, so that the game notices it. 0 is the original behaviour."), bind_slider(context, field(&Settings::input_buffer_ms), 0, 250, 10, P::tr("%1 ms")));
    page->body->addWidget(timing);
    return page;
}
} // namespace airxonix::launcher
