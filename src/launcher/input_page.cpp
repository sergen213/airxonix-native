#include <QCoreApplication>
#include <QGridLayout>
#include <QKeyEvent>
#include <QPointer>
#include <SDL3/SDL_gamepad.h>
#include "launcher/pages.h"
#include "launcher/theme.h"

namespace airxonix::launcher {
namespace {
struct P { Q_DECLARE_TR_FUNCTIONS(InputPage) };

struct Key { int qt, vk; };
constexpr Key kKeys[] = {
    {Qt::Key_Left, 0x25}, {Qt::Key_Up, 0x26}, {Qt::Key_Right, 0x27}, {Qt::Key_Down, 0x28}, {Qt::Key_Backspace, 0x08}, {Qt::Key_Tab, 0x09}, {Qt::Key_Return, 0x0D}, {Qt::Key_Shift, 0x10}, {Qt::Key_Control, 0x11}, {Qt::Key_Alt, 0x12},
    {Qt::Key_CapsLock, 0x14}, {Qt::Key_Escape, 0x1B}, {Qt::Key_Space, 0x20}, {Qt::Key_PageUp, 0x21}, {Qt::Key_PageDown, 0x22}, {Qt::Key_End, 0x23}, {Qt::Key_Home, 0x24}, {Qt::Key_Insert, 0x2D}, {Qt::Key_Delete, 0x2E},
    {Qt::Key_Semicolon, 0xBA}, {Qt::Key_Equal, 0xBB}, {Qt::Key_Comma, 0xBC}, {Qt::Key_Minus, 0xBD}, {Qt::Key_Period, 0xBE}, {Qt::Key_Slash, 0xBF}, {Qt::Key_QuoteLeft, 0xC0}, {Qt::Key_BracketLeft, 0xDB}, {Qt::Key_Backslash, 0xDC}, {Qt::Key_BracketRight, 0xDD}, {Qt::Key_Apostrophe, 0xDE}};
constexpr Key kPad[] = {{Qt::Key_Left, 0x64}, {Qt::Key_Up, 0x68}, {Qt::Key_Right, 0x66}, {Qt::Key_Down, 0x62}, {Qt::Key_Home, 0x67}, {Qt::Key_End, 0x61}, {Qt::Key_PageUp, 0x69}, {Qt::Key_PageDown, 0x63}, {Qt::Key_Clear, 0x65}, {Qt::Key_Insert, 0x60}, {Qt::Key_Delete, 0x6E},
    {Qt::Key_Asterisk, 0x6A}, {Qt::Key_Plus, 0x6B}, {Qt::Key_Minus, 0x6D}, {Qt::Key_Period, 0x6E}, {Qt::Key_Comma, 0x6E}, {Qt::Key_Slash, 0x6F}};

// Shows a key; after a click the next key pressed replaces it. Escape and losing the focus cancel.
class KeyButton : public QPushButton {
public:
    KeyButton(Context& context, Action action, std::function<void(int)> assign) : context_(context), action_(action), assign_(std::move(assign)) {
        setAutoDefault(true);
        setMinimumWidth(150);
        connect(this, &QPushButton::clicked, this, [this] { listen(true); });
        follow(context, this, [this] { show_key(); });
    }
protected:
    bool event(QEvent* e) override {
        if (listening_ && (e->type() == QEvent::KeyPress || e->type() == QEvent::ShortcutOverride)) {
            auto* k = static_cast<QKeyEvent*>(e); // before Tab moves the focus and Space clicks
            e->accept();
            if (e->type() == QEvent::ShortcutOverride || k->isAutoRepeat()) return true;
            if (k->key() == Qt::Key_Escape && action_ != Action::Back) listen(false); // "Back" is the one that may want Escape itself
            else if (const int vk = virtual_key(k->key(), k->modifiers())) {
                swallow_release_ = true;
                listen(false);
                assign_(vk);
            }
            return true;
        }
        if (e->type() == QEvent::KeyRelease && (listening_ || std::exchange(swallow_release_, false))) return true;
        return QPushButton::event(e);
    }
    void focusOutEvent(QFocusEvent* e) override { listen(false); QPushButton::focusOutEvent(e); }
private:
    void listen(bool on) { listening_ = on; setProperty("primary", on); repolish(this); show_key(); }
    void show_key() {
        const int key = context_.settings.get().bindings[action_].key;
        setText(listening_ ? P::tr("Press a key…") : key ? virtual_key_name(key) : P::tr("Not used"));
    }
    Context& context_;
    Action action_;
    std::function<void(int)> assign_;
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
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return P::tr("Direction pad up");
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return P::tr("Direction pad down");
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return P::tr("Direction pad left");
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return P::tr("Direction pad right");
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return P::tr("Paddle right 1 (R4)");
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return P::tr("Paddle left 1 (L4)");
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return P::tr("Paddle right 2 (R5)");
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return P::tr("Paddle left 2 (L5)");
    default: return P::tr("Button %1").arg(b);
    }
}
constexpr int kPadButtons[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2};

QString action_title(Action action) {
    // The titles in app/bindings.cpp, listed here for lupdate.
    [[maybe_unused]] static const char* const kTitles[] = {
        QT_TRANSLATE_NOOP("InputPage", "Forward"), QT_TRANSLATE_NOOP("InputPage", "Backward"), QT_TRANSLATE_NOOP("InputPage", "Left"), QT_TRANSLATE_NOOP("InputPage", "Right"),
        QT_TRANSLATE_NOOP("InputPage", "Choose"), QT_TRANSLATE_NOOP("InputPage", "Back, game menu"), QT_TRANSLATE_NOOP("InputPage", "Pause"), QT_TRANSLATE_NOOP("InputPage", "Restart the level"),
        QT_TRANSLATE_NOOP("InputPage", "Save the game"), QT_TRANSLATE_NOOP("InputPage", "Load a game"), QT_TRANSLATE_NOOP("InputPage", "Next piece of music"), QT_TRANSLATE_NOOP("InputPage", "Classic or Enhanced picture"),
        QT_TRANSLATE_NOOP("InputPage", "Screenshot"), QT_TRANSLATE_NOOP("InputPage", "Developer overlay"), QT_TRANSLATE_NOOP("InputPage", "Full screen"),
        QT_TRANSLATE_NOOP("InputPage", "Save a checkpoint (practice)"), QT_TRANSLATE_NOOP("InputPage", "Load the checkpoint (practice)")};
    static_assert(std::size(kTitles) == kActionCount);
    return P::tr(info(action).title.data());
}

// One line for each action with its key and its controller button. A key or button belongs to one action only: giving it
// to another takes it away from the first, and the notice below the changed line says so.
class BindingTable : public QWidget {
public:
    explicit BindingTable(Context& context) : context_(context), grid_(new QGridLayout(this)), notice_(new Banner(this)) {
        grid_->setContentsMargins(0, 0, 0, 0);
        grid_->setHorizontalSpacing(10);
        grid_->setVerticalSpacing(8);
        grid_->setColumnStretch(0, 1);
        const QString headings[] = {P::tr("Action"), P::tr("Key"), {}, P::tr("Controller")};
        for (int column = 0; column < 4; ++column) grid_->addWidget(text_label(headings[column], "muted"), 0, column);
        std::vector<Option<int>> buttons{{P::tr("Not used"), -1}};
        for (const int b : kPadButtons) buttons.push_back({pad_button_name(b), b});
        for (const auto& entry : all_actions()) {
            const Action action = entry.action;
            const QString title = action_title(action), id = QString::fromUtf8(entry.id.data(), qsizetype(entry.id.size()));
            const int row = row_of(action);
            auto* key = new KeyButton(context, action, [this, action](int vk) { assign_key(action, vk); });
            key->setObjectName("key_" + id);
            key->setAccessibleName(P::tr("Key for “%1”").arg(title));
            auto* clear = button({}, "cross");
            clear->setObjectName("clear_" + id);
            clear->setProperty("compact", true);
            clear->setToolTip(P::tr("Take the key away"));
            clear->setAccessibleName(P::tr("Take the key away from “%1”").arg(title));
            follow(context, clear, [&context, clear, action] { clear->setEnabled(context.settings.get().bindings[action].key != 0); });
            QObject::connect(clear, &QPushButton::clicked, this, [this, action, key] { key->setFocus(); assign_key(action, 0); });
            const Field<int> button_field{[action](Settings& s) -> int& { return s.bindings[action].button; }, false};
            auto* pad = new PadChoice(context, button_field, buttons, [this, action](int b) { assign_button(action, b); });
            pad->setObjectName("pad_" + id);
            pad->setAccessibleName(P::tr("Controller button for “%1”").arg(title));
            auto* name = text_label(title, "rowtitle");
            name->setBuddy(key);
            grid_->addWidget(name, row, 0, Qt::AlignVCenter);
            grid_->addWidget(key, row, 1);
            grid_->addWidget(clear, row, 2);
            grid_->addWidget(pad, row, 3);
        }
    }
    void clear_notice() { notice_->clear(); }

private:
    // Shows the stored button; a choice goes through assign_button() instead of straight into the settings.
    class PadChoice : public Choice {
    public:
        PadChoice(Context& context, Field<int> f, const std::vector<Option<int>>& options, std::function<void(int)> assign) {
            setProperty("opens_only", true);
            auto values = std::make_shared<std::vector<int>>();
            for (const auto& o : options) { addItem(o.name); values->push_back(o.value); }
            follow(context, this, [this, &context, f, values] {
                const int value = f.read(context.settings.get());
                auto it = std::ranges::find(*values, value);
                if (it == values->end()) { // set by hand in the file
                    addItem(pad_button_name(value));
                    values->push_back(value);
                    it = values->end() - 1;
                }
                setCurrentIndex(int(it - values->begin()));
                update();
            });
            connect(this, &QComboBox::currentIndexChanged, this, [values, assign = std::move(assign)](int i) { if (i >= 0) assign((*values)[size_t(i)]); });
        }
    protected:
        // Stepping through the closed list would take every button on the way from its action.
        void wheelEvent(QWheelEvent* e) override { e->ignore(); }
        void keyPressEvent(QKeyEvent* e) override {
            if (e->key() == Qt::Key_Tab || e->key() == Qt::Key_Backtab || e->key() == Qt::Key_Escape) return Choice::keyPressEvent(e);
            if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) return e->ignore();
            showPopup();
        }
    };

    static int row_of(Action a) { return 1 + int(a) * 2; } // the line after it has room for the notice

    void assign_key(Action action, int vk) {
        std::optional<Action> before;
        context_.settings.change([&](Settings& s) { before = s.bindings.assign_key(action, vk); });
        report(action, before, vk ? virtual_key_name(vk) : QString());
    }
    void assign_button(Action action, int b) {
        std::optional<Action> before;
        context_.settings.change([&](Settings& s) { before = s.bindings.assign_button(action, b); });
        report(action, before, pad_button_name(b));
    }
    void report(Action action, std::optional<Action> before, const QString& input) {
        notice_->clear();
        if (!before) return;
        grid_->removeWidget(notice_);
        grid_->addWidget(notice_, row_of(action) + 1, 0, 1, 4);
        const Binding left = context_.settings.get().bindings[*before];
        notice_->show_message(Tone::Warn, P::tr("“%1” was used for “%2” and now belongs to “%3”.").arg(input, action_title(*before), action_title(action)),
                              !left.key && left.button < 0 ? P::tr("“%1” has no key and no button any more.").arg(action_title(*before)) : QString());
    }

    Context& context_;
    QGridLayout* grid_;
    Banner* notice_;
};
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
    case 0x1B: return P::tr("Escape");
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
    auto* page = new Page(P::tr("Input"), P::tr("The game knows four directions, one at a time. Changes count from the next start of the game."));
    auto* controls = new Card(P::tr("Keys and buttons"));
    controls->body->addWidget(text_label(P::tr("Choose a key, then press the new one. Escape leaves it as it was."), "muted"));
    auto* table = new BindingTable(context);
    controls->body->addWidget(table);
    controls->body->addSpacing(6);
    auto* defaults = button(P::tr("Reset"));
    defaults->setObjectName("default_bindings");
    QObject::connect(defaults, &QPushButton::clicked, table, [&context, table] { table->clear_notice(); context.settings.change([](Settings& s) { s.bindings = {}; }); });
    controls->add_row(P::tr("Back to the standard"), P::tr("Gives every action its first key and button again."), defaults);
    controls->add_row(P::tr("Also steer with W A S D"), P::tr("In addition to the keys above, unless one of the four has another use there."), bind_toggle(context, field(&Settings::wasd)));
    page->body->addWidget(controls);

    auto* pad = new Card(P::tr("Controller"));
    pad->add_row(P::tr("Dead zone"), P::tr("How far the stick moves before your craft reacts. Raise it if the craft moves by itself."), bind_slider(context, field(&Settings::pad_dead_zone), 100, 0, 90, 5, percent_format()));
    auto* snap = bind_slider(context, field(&Settings::pad_snap), 100, 0, 40, 5, percent_format());
    snap->setObjectName("pad_snap");
    pad->add_row(P::tr("Hold the direction"), P::tr("How much further the stick has to turn before the direction changes. Raise it if you turn by accident, lower it for quicker turns."), snap);
    pad->add_row(P::tr("Vibration"), P::tr("When an area is filled, a line is hit or a life is lost."), bind_toggle(context, field(&Settings::rumble)));
    page->body->addWidget(pad);

    auto* timing = new Card(P::tr("Timing"));
    timing->add_row(P::tr("Keep short taps"), P::tr("Holds a very short key press at least this long, so that the game notices it. 0 is the original behaviour."), bind_slider(context, field(&Settings::input_buffer_ms), 0, 250, 10, P::tr("%1 ms")));
    page->body->addWidget(timing);
    return page;
}
} // namespace airxonix::launcher
