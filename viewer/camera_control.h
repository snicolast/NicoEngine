// The viewer's free camera and what moves it: the right button held looks
// around, W A S D fly along its own axes and Q E along the world's up; Maya's
// way too, with Alt the left button orbits about the centre of interest, the
// middle one slides the view and the right one goes nearer or farther, as the
// wheel does. Its first move away from the game's camera swaps a long lens of
// the game's for a normal one (take).
//
// The window's mouse and keyboard are read by the viewer, which gives them
// here as they are each picture (Mouse, fly); what the camera looks at (the
// frame as it sees it, the picture's layout, the selected model) it asks
// through Host. No window and no game are needed: tests/camera_control_test.cpp
// runs it by itself.
#pragma once
#include <string>

#include "free_view.h"
#include "nico_frame.h"

namespace viewer {

class CameraControl {
public:
    struct Host {
        virtual ~Host() = default;
        // The frame as the free camera sees it, and how it is laid in the window
        virtual const nico::Frame& seen() const = 0;
        virtual nico::Layout layout() const = 0;
        // The world's up in the frame's space
        virtual const float* up() const = 0;
        // What is drawn (picked through, for what is in the middle of the picture)
        virtual nico::Options options() const = 0;
        // Where the selected model is and how large, when it is part of the
        // world (the camera can go to it). nullptr: none
        virtual const nico::Bounds* target() const = 0;
        virtual void say(const std::string& what) = 0;
    };
    explicit CameraControl(Host& host) : host_(host) {}

    // What the mouse is doing to the camera while a button is held: looking
    // around (the right button), or Maya's three with Alt (left, middle, right)
    enum class Drag { None, Look, Orbit, Track, Dolly };

    // The mouse as it is now: its buttons as the hand has them (left,
    // middle, right), Alt, whether it is over the picture and not taken by
    // one of the editor's panels, and where it is on the screen
    struct Mouse {
        bool down[3] = {};
        bool alt = false;
        bool over_picture = false;
        bool taken = false;
        int x = 0, y = 0;
    };
    // What the mouse did: a drag began (the pointer hidden) or ended (shown
    // again), the pointer to be put back at anchor (so it never reaches an
    // edge of the screen), the picture and the panel to be made again
    struct Done {
        bool began = false, ended = false, put_back = false, scene = false, panel = false;
        int anchor_x = 0, anchor_y = 0;
    };

    const nico::Camera& camera() const { return cam_; }
    bool free() const { return cam_.moved(); }   // not the game's camera
    float speed() const { return speed_; }       // flying, units (metres) a second
    Drag drag() const { return drag_; }
    bool flying() const { return drag_ == Drag::Look; }

    // Back to the game's camera (R)
    void reset() { cam_.reset(); }
    // The game goes on: no drag, no wheel. true: a drag was going (its pointer to be shown again)
    bool let_go();
    // The wheel turned that many notches, for the next mouse()
    void wheel(float notches) { wheel_ += notches; }

    // Each picture, while the frame is looked at: the buttons, the drags and the wheel
    Done mouse(const Mouse& m);
    // ...and the keys: right, rise and ahead each -1, 0 or 1, `pace` faster
    // or slower (Shift, Ctrl). true: the camera moved
    bool fly(float right, float rise, float ahead, float pace, float dt);

    // The first move away from the game's camera. The game films some shots
    // (its attract sequence) from far away through a long lens, a few
    // degrees wide: flown with, it shows next to no perspective. A normal lens
    // takes its place, and the camera goes forward to where that lens shows
    // what was in the middle of the picture as large as it was. true when it
    // did (the frame seen is then a frame behind)
    bool take();
    // How far ahead the camera's centre of interest is: the selected model
    // when the camera is on it, or else whatever is in the middle of the
    // picture. false with nothing there (the sky): as far as the last time
    bool find_interest();
    float interest() const { return interest_; }
    // In front of what is at `b`, turned as the camera is (F)
    void go_to(const nico::Bounds& b);
    // A wider or a narrower lens than the game's, between 5 and 140 degrees from top to bottom
    void widen(float by);
    // The size of a pixel of the window at distance 1 from the camera
    float pixel_size() const;

private:
    const nico::View* main_view() const;

    Host& host_;
    nico::Camera cam_;
    float speed_ = 10.0f;
    Drag drag_ = Drag::None;
    int drag_button_ = 0;
    int anchor_x_ = 0, anchor_y_ = 0;
    bool was_down_[3] = {};
    float interest_ = 10.0f;   // how far ahead the camera's centre of interest is (Maya's name): orbits turn about it
    float wheel_ = 0;          // notches turned since the last mouse()
};

}   // namespace viewer
