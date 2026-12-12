// Every mouse Windows lists, each read by itself (raw input), so that a
// second mouse, or a light gun that Windows sees as a mouse, can be player
// 2's gun (frame/controls.h, Mouse; whose gun each is, the light gun module
// says). First written for The Lost World's own window (its
// src/runtime/raw_mice.cpp).
//
// Each one has its own place: a mouse moves it as far as the mouse moved
// (without the system pointer's acceleration), from where the system's
// pointer was when it first moved, and it stays inside the window; a light
// gun (or a tablet) puts it where it points on the screen. Places are
// the window's own pixels (its client area).
//
// The window's owner registers the window (init) and hands over its
// WM_INPUT (VkPresenter::raw_input).
#pragma once
#include <windows.h>

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace nico {

class Devices;

class RawMice {
public:
    struct Device {
        std::string id;          // the device's path, in small letters: the same each time it is plugged in
        std::string name;        // its product's name, or its maker's and product's numbers
        bool absolute = false;   // it says where on the screen it points
        bool placed = false;     // where it is, is known
        POINT at{};              // the window's pixels
        bool left = false, right = false, middle = false;
        bool x1 = false, x2 = false;   // its buttons 4 and 5
        unsigned presses = 0;    // the left button's, since it was first seen
        // Each button's presses since it was first seen (left, right,
        // middle, 4, 5): a menu's key row tells by them which mouse or light
        // gun pressed what, even pointing off the window
        unsigned downs[5] = {};
        double heard = -1;       // seconds (steady clock) of its last report; -1: none yet
    };

    // false: no raw input (a single mouse, the system's pointer, as ever)
    bool init(HWND window);
    void on_input(HRAWINPUT input);
    // Every mouse Windows lists now (the list asked for again four times a
    // second), what each is doing; Remote Desktop's own mouse left out
    const std::vector<Device>& devices();
    // The system's pointer kept inside the window (its client area), or let go
    void confine(bool on);
    // A window of this program is in front (else no report comes: devices()
    // lets every button go)
    bool in_front() const;

private:
    struct Mouse {
        HANDLE handle = nullptr;
        Device d;
        LONG x = 0, y = 0;   // screen pixels
    };
    Mouse& find(HANDLE handle);
    void list_all();
    void area();
    void release_all();

    HWND window_ = nullptr;
    std::vector<Mouse> mice_;
    std::vector<HANDLE> listed_;   // what Windows lists, as last asked
    double listed_at_ = -1;
    RECT area_{};                  // the client area, screen pixels
    bool have_area_ = false, confined_ = false;
    std::vector<Device> out_;
};

// What a menu waiting for a key hears besides the keyboard (frame/settings.h's
// inputs, as Virtua Cop 2's controls.ini names them): a joystick's button (a
// gamepad's too, a GUN4IR in gamepad or hybrid mode) or a mouse's or light
// gun's right, middle, 4 or 5 button, each by its device. Asked once a
// picture, also while nobody listens: it keeps what every mouse had pressed so far
class InputListener {
public:
    // A press since the last call, as an input (0: none). `refused`: a left
    // button was pressed, which stays the gun's trigger: the line that says
    // so ("" none). `devices`: the joysticks (nullptr: none); `mice` nullptr
    // or with no devices: the mouse's buttons of any mouse, as keys
    // (KEY_MOUSE_RIGHT, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2)
    int hear(const Devices* devices, RawMice* mice, std::string* refused = nullptr);

private:
    std::vector<std::pair<std::string, std::array<unsigned, 5>>> downs_;
    bool keys_were_[4] = {false, false, false, false};
};

}   // namespace nico
