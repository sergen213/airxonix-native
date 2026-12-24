#pragma once
#include <QObject>
#include <QTimer>

struct SDL_Gamepad;
namespace airxonix::launcher {
enum class PadButton { Up, Down, Left, Right, Accept, Back, PageBefore, PageAfter };

// Moves the keyboard focus with a game controller while one of the launcher's windows is active.
class GamepadNavigator : public QObject {
    Q_OBJECT
public:
    explicit GamepadNavigator(QObject* parent = nullptr);
    ~GamepadNavigator() override;
    void press(PadButton);           // what a button does; also the test entry point
    static bool in_use();            // a button has been pressed since the start

signals:
    void page_step(int by);
    void back();                     // not used by a menu or dialog
    void focus_sidebar();
    void focus_content();

private:
    void poll();
    QTimer timer_;
    SDL_Gamepad* pad_ = nullptr;
    unsigned held_ = 0;
    qint64 repeat_at_ = 0;
    bool ready_ = false;
};
} // namespace airxonix::launcher
