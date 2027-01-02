// Where frames come from: a game, through its adapter. A Source reads the
// snapshots a game saves (F9: out/snap/snap_<frame>.bin) and makes the frame
// that was on screen; a Live is the game itself, running, and makes each
// frame as the game does.
//
// Whoever uses a source (the viewer) knows no game: an adapter is a game's
// module the engine loaded (host/game_module.h), or compiled into the
// program and found in a list (the viewer's is made by CMakeLists.txt).
// Their frames reach it through the game API's tables of them
// (frame_tables.h), the same either way.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "controls.h"
#include "nico_frame.h"
#include "settings.h"

namespace nico {

// What the renderer adds to the game's light (its Effects), as the frames
// are made for it: a game's own builder may light or lay out its world to
// fit (Sega Rally 2's FOREST)
// A game's calibration of the extras: how strong each is when a player
// turns it on. Set by whoever ports the game, in the editor (Game >
// Calibrate the effects), and compiled into the game, its own program and
// the engine alike (its src/video/look.h): a player only turns each on or
// off, in the game's own menu (nico::Extras)
struct Look {
    // Sun: 1 the strongest (the sun +45%, and the ambient, all the light the
    // shade has, -40%: made for Sega Rally 2's bright desert), 0.4 the shade
    // keeps its detail
    float sun = 1.0f;
    // Self-lit: how bright the game's own program draws a self-lit polygon
    // that has no shade of its own (Material::SelfLit without OwnShade): 1 as
    // coloured, 1.5 half as bright again. Not an effect: part of the game's
    // picture, always on
    float self_lit = 1.0f;
    // How much of a gentle S-curve about the mid-tones a world's picture
    // takes, under its HUD: 0 as drawn, 0.22 a little more contrast (the
    // shadows a few steps darker, the lights a few brighter). Not an effect
    // either: always on
    float contrast = 0.22f;
    // HDR lighting: where the highlights start to roll off towards white
    // (below it the picture is as drawn), and the least exposure a bright
    // scene is given (1: never darker than drawn)
    float hdr_knee = 0.9f;
    float hdr_least = 1.0f;
    // Bloom: how much of a bright sky glows away from the sun. 0.2 keeps the
    // glow around the sun and lets go of it as the whole sky gets bright (a
    // pale sky over snow washed the picture out in white); 1: all of the
    // sky's bright part glows, wherever the sun is
    float sky_glow = 0.2f;
    // Sun shadows: how much of the sun's light a shadow cuts (1: all of it),
    // and how far ahead of the camera they are drawn, in the world's units
    // (the map is spread over that reach: a longer one is coarser)
    float shadow_depth = 1.0f;
    float shadow_range = 100.0f;
    // ... and the size of world (its farthest scenery, in its units) under
    // which a scene is taken to be indoors, a small world under a roof, and
    // gets none (0: every scene with a sun gets them)
    float shadow_indoors = 120.0f;
    // Ambient occlusion: its radius in the world's units (0: by the size of
    // the world, 6 at most, and gentler in a small one); the heights above
    // the ground between which it fades out (high 0: at no height; a game
    // whose scenery high up is a stage set, a flat ceiling of foliage, the
    // tops of painted walls); with ray tracing, how much the share of the
    // rays that meet something darkens; and whether those rays also meet the
    // models that move (a game of creatures, which shade themselves and the
    // ground they stand on; not one of cars, lit by their own probes, and of
    // flat spectators)
    float ao_radius = 0.0f;
    float ao_low = 0.0f, ao_high = 0.0f;
    float ao_traced = 1.3f;
    bool ao_actors = false;
    // ... its radius by the size of the world (ao_radius 0): that share of
    // the farthest scenery, and the most it is (1.5 the least)
    float ao_share = 0.01f;
    float ao_most = 6.0f;
    // ... with ray tracing, its rays no longer than the radius the picture's
    // own occlusion reaches on screen (a game of small worlds, a few units
    // across, where the radius took in whole walls, grey and grainy)
    bool ao_traced_cap = false;
    // ... and whether it falls on the views drawn with the world's camera
    // beside the world (a game's soldiers and walkers on the ground, in a
    // view of their own, which it darkened too much; false: they are drawn
    // after it, and keep the sun's shadows)
    bool ao_with_world = true;
    // Ray tracing: the models that move are solid to the sun's rays, whole:
    // the clear texels of their cut-out textures and their glass stop them,
    // and they cast from any height (a game of cars: their decals are cut-outs
    // over the bodywork, holes in a car's shadow, and so were their windows).
    // With or without ray tracing, the renderer then takes those that shine
    // for cars, and fills their shaded sides as it does the player's.
    // false: they cast as the scenery does, cut-outs by their texture, nothing
    // see-through, nothing high above the ground (a game whose doors, fences
    // and barriers are such models as much as its creatures)
    bool actors_solid = true;
    // DLAA and DLSS: the alpha of the 3D image (where the picture behind
    // shows through) goes through DLAA too, a second run of it, not the
    // renderer's own plain filter over time, which costs a fraction. The
    // two do not draw an edge alike, least where DLSS enlarges the image: a
    // dark and a light pixel along every outline, seen where a thing is the
    // colour of what is behind it (a game whose fog hides scenery against a
    // fogged backdrop)
    bool alpha_dlaa = false;
    // The world's spotlight (the hardware's one lamp) takes turns between two
    // players' torches, a game frame each (a game for two light guns): both
    // are drawn in every picture, steady instead of flickering, and a lamp
    // left at the exact middle of the view, by a player not in the game, is
    // left out (render/lamp_turns.h)
    bool lamp_turns = false;
    // Ray tracing: how many rays each pixel of the traced ambient occlusion
    // sends (9 or more: about half of them first, the rest only where one of
    // those meets something), and how many cover the sun's disc where a
    // shadow's edge is soft (under 8: only the four on its rim, shared
    // between neighbouring pixels). More are smoother; fewer cost the
    // graphics card less, most in a world full of foliage, where nearly
    // every ray meets something and nearly all the shade is half-light
    int ao_rays = 20;
    int shadow_rays = 24;
    // Surface relief (Game::touches, Surface relief): how far from the
    // camera the textures' light and dark still read as relief, in the
    // world's units (each pixel of it costs two more texture reads)
    float relief_reach = 120.0f;
    // The colour saturation a player starts with (Colour saturation: 1 as
    // the game drew it)
    float saturation = 1.0f;
    // Distance haze: how much of the haze's colour the farthest scenery takes
    // (0 to 1), where it starts, and how far past that it is most of the way
    // there (both in shares of the farthest scenery: less, nearer)
    float haze_most = 0.4f;
    float haze_start = 0.1f;
    float haze_reach = 0.5f;
    // ... how much of its colour is that of the picture behind the world by
    // the horizon (the rest a pale haze), and how much of the haze that
    // picture takes itself, most at the horizon and none high in the sky (a
    // game whose far scenery stands before a painted one, which stayed clear)
    float haze_sky = 0.3f;
    float haze_backdrop = 0.0f;
    // How much the far haze keeps to the horizon: 0 the same however high it
    // is seen (as before a game could say), 1 none of it above some 12
    // degrees. For a sky that is part of the game's world, no farther than
    // its farthest scenery: hazed whole otherwise, up to the top
    float haze_low = 0.0f;
    // What a player starts with of the 2D filter: the screen's own letters,
    // HUD and pictures with their edges redrawn smooth (xBR), or, false, in
    // the square pixels the board drew
    bool smooth_2d = true;
    // The world's units in a metre: the renderer's own distances (how far the
    // sun's rays go, how high above the ground a caster may stand, how soft a
    // particle's edge is) are metres
    float metre = 1.0f;
    // Sun shadows on the surfaces the game shaded by itself (Material::
    // OwnShade): how much of their light a shadow takes, as does facing away
    // from the sun (0: none falls on them; a game that painted the light of
    // most of its world has hardly any shadow otherwise)
    float painted_shadow = 0.0f;
    // ... and none in a world whose ambient light is under this, taken for a
    // place without daylight (a cave, a hall, night), which its roof would
    // shade whole (0: in every one)
    float shadow_daylight = 0.0f;
    // A game whose sun is held to the camera, turning with it: that light
    // (its direction in the view: right, up, back; all 0: none is), and where
    // the sun stands in the world in its place while the sun's shadows or its
    // bounced light are on: degrees round from the world's x to its z, and
    // above the ground. Its other lights stay as the game has them
    float sun_held[3] = {0, 0, 0};
    float sun_round = 0.0f, sun_height = 45.0f;
    bool operator==(const Look&) const = default;
};

struct Lighting {
    bool sun = false;       // a stronger, warmer sunlight where the sky is clear
    bool shadows = false;   // the sun's shadows, cast by the renderer
    bool operator==(const Lighting&) const = default;
};

// A thing the game places in its world by itself, from a table of its own
// that it fills when a stage starts (Sega Rally 2's course objects: its
// spectators, cameramen, cones, signs...), and each frame puts in the scene
// only when it is near the camera. Its place is in the game's own numbers,
// as the table has it: not the frame's (a view's space is its camera's)
struct WorldObject {
    std::string kind;            // the game's name for what it is
    uint32_t type = 0;           // ... and its number for it
    float place[3] = {0, 0, 0};  // where, in the game's world
    int track = -1;              // the point of the track it goes with (-1: none, there always)
    bool shown = false;          // in the scene this frame
    bool off = false;            // the game has it not drawn
};

// What of a game's pack a frame is made with
struct PackUse {
    bool textures = false;   // its pictures in the place of the game's textures (Material::replacement)
    bool screen = false;     // its letters and placed pictures in the 2D (Frame::letters, placed)
    static constexpr PackUse all() { return {true, true}; }
    bool operator==(const PackUse&) const = default;
};

class Source {
public:
    virtual ~Source() = default;
    // The game's own files the frames are made with, from its data folder
    // (Model 3: vrom.bin, the models kept in ROM). false: something is
    // missing, told in `note`; frames are made all the same, without it
    virtual bool load_data(const std::string& dir, std::string& note) = 0;
    // The folder of a pack to take replacement pictures from: textures, for
    // a renderer that keeps `slots` of them at most, and what the pack has
    // for the screen's 2D (letters, placed pictures). false: no pack there
    virtual bool set_texture_pack(const std::string& dir, uint32_t slots) = 0;
    // A snapshot file. false with the reason in `error`, and the one that was open stays
    virtual bool open(const std::string& path, std::string& error) = 0;
    // How much wider than the game's screen the picture is shown (1: as
    // wide), for the frames made from now on: what a game draws over its
    // whole screen (a fade) is made that wide
    virtual void wide(float by) = 0;
    // Whether the game's skies are drawn anew, as the game that can run has
    // them set (Live::skies), for the frames made from now on
    virtual void skies(bool on) { (void)on; }
    // What the renderer adds to the light, for the frames made from now on.
    // With the sun's shadows, a texture the game has with a shadow painted in
    // is drawn as the one without it, or the shadow came twice (Sega Rally
    // 2's FOREST road)
    virtual void lighting(Lighting lit) { (void)lit; }
    // The game's calibration of the extras, as compiled (none: the strongest)
    virtual Look look() const { return {}; }
    // Every model the board's memory holds, near or far, at its nearest
    // level of detail (a whole course), and not only what the game draws from
    // where its camera is; `discarded`: what the game turned off as well. For
    // the frames made from now on
    virtual void whole(bool on, bool discarded) { (void)on, (void)discarded; }
    // The frame of the open snapshot, with what is asked of the pack: the
    // pictures it then names are handed over by take_images
    virtual void frame(PackUse pack, Frame& out) = 0;
    // The pack's pictures the frames made since the last call need
    virtual std::vector<Image> take_images() = 0;
};

// A game running inside the engine. Its adapter starts the game's own
// program, which goes at its own pace on a thread of its own; whoever shows
// the game asks for the newest frame as often as it draws one.
//
// A game is started once: it cannot be stopped half way and started again,
// only held. Stopped before the program ends (its project closed), it stands
// still until then, and is not started again in that run.
class Live {
public:
    virtual ~Live() = default;
    // As Source's
    virtual bool set_texture_pack(const std::string& dir, uint32_t slots) = 0;
    // Starts the game with its own files in `data_dir` (the ones its build
    // takes from the ROM). What the game keeps from one run to the next (a
    // cabinet's settings and records) goes to `save_dir`, made if missing.
    // false with the reason in `error`: nothing was started
    virtual bool start(const std::string& data_dir, const std::string& save_dir, std::string& error) = 0;
    // Which way the game is played (NICO_EXPERIENCE_*): the PC edition or the
    // arcade game as it was. Before it starts, and whenever it changes; never
    // said: the game decides
    virtual void experience(int which) { (void)which; }
    // PLAY, chosen in the program's main menu: a game begins, straight at its
    // player's first choice, unseen until then (shown()) and held or not. A
    // game that does nothing with it is shown as it is
    virtual void begin_game() {}
    // Whether the game has a picture to show now: not on its power-on tests,
    // nor while begin_game() is under way
    virtual bool shown() const { return true; }
    // Whether a game goes, for one that begins them with begin_game(): from
    // the player's first choice until its game over has been seen
    virtual bool in_game() const { return false; }
    // The main menu was chosen over a game half way: it goes back, unseen and
    // held or not, to what it shows between games, where in_game() is false.
    // false: it cannot, and only a new run of the program is at its beginning
    virtual bool go_home() { return false; }
    // Sync to monitor (monitor_sync.h), for a game that can (Game::refreshes):
    // its frames go by the screen's refreshes, `hz` a second (0: by its own
    // clock), and each refreshed() begins one
    virtual void by_refresh(double hz) { (void)hz; }
    virtual void refreshed() {}
    // The game stands still, its sound too, until it is let go
    virtual void hold(bool on) = 0;
    // The gamepads and the other devices the game is played with besides the
    // keyboard (controls.h), from now until the game stops; nullptr: none.
    // Whoever shows the game reads them, as often as it gives the controls.
    // They may be given before the game starts: a menu's pages about them
    // (pages() below) are there from then on
    virtual void devices(Devices* all) = 0;
    // The game's controls, as often as a picture is drawn: `held` tells
    // whether a key (a Windows virtual-key code) is down, and the devices
    // are taken as they are. nullptr: nothing is held on the keyboard or on
    // a device (the window is behind another, the game is held)
    virtual void controls(const std::function<bool(int)>* held) = 0;
    // MENU, a player's input for the game's menu (the light guns' own row,
    // modules/light_guns.h): which players pressed it since the last call,
    // bit 0 player 1's, bit 1 player 2's. Asked at every picture whether the
    // game goes, is held or has a menu over it; `held` as controls()' and
    // nullptr when nothing is to be read (an input held then is no press
    // until let go). Whoever shows the game decides what it does (the
    // engine's window: what F1 does). A game with no such input: 0
    virtual int menu(const std::function<bool(int)>* held) { (void)held; return 0; }
    // Whether a pad asked for the pause at the last controls(): its START,
    // pressed by a player who is in the game already (by one who is not, it
    // joins the game). A game's own program opens its pause menu for it
    virtual bool pause_asked() const { return false; }
    // Where the mouse points, for the controls() that comes next: across and
    // down the game's own screen, 0..1 each (beyond: in the sides of a wider
    // picture, or outside it). Not said before a controls(): nowhere known.
    // Its buttons are among the keys (`held`, by their virtual-key codes)
    virtual void pointer(float x, float y) { (void)x, (void)y; }
    // Every mouse read by itself (controls.h, Mouse), each where it points
    // as the pointer is: said before each controls(), and while a menu is
    // shown (its pages may list them). Never said: none
    virtual void mice(const std::vector<Mouse>& all) { (void)all; }
    // Whether the game is aimed at the picture (a game of light guns, whose
    // sights may be its own): the mouse's arrow has no place on it
    virtual bool aimed() const { return false; }
    // Whether the pointer is to be kept inside the window while the game
    // plays (two mice that both move it, for two guns, or a player who asked)
    virtual bool confine_pointer() const { return false; }
    // As Source's
    virtual void wide(float by) = 0;
    // As Source's, and the game's builder is told (game::live_before_build)
    virtual void lighting(Lighting lit) { (void)lit; }
    // As Source's (a frame the game is held on)
    virtual void whole(bool on, bool discarded) { (void)on, (void)discarded; }
    // Whether a player has the game's skies drawn anew (one of its settings)
    virtual bool skies() const { return false; }
    // What the game has placed in its world by itself (WorldObject), as its
    // memory has it now: a game held, for it goes on changing while it runs.
    // Empty: none, or a game that keeps no such table
    virtual std::vector<WorldObject> objects() const { return {}; }
    // The guns' sights to draw over the picture now (controls.h, Sight):
    // a game played with light guns. Empty: none
    virtual std::vector<Sight> sights() const { return {}; }
    // A white frame the window is to draw along its edges, a fraction of its
    // height (VkPresenter::set_gun_border): the border a light gun with a
    // camera finds the screen by. 0: none
    virtual float gun_border() const { return 0; }
    // The weather the game asks for (NicoWeather: -1 its own light, else a
    // kind of R3DWeather::NAMES), where the player leaves it to the game;
    // and after each picture what of the renderer's weather it hears: how
    // much rain falls (0..1), the strikes begun so far and the last one's id
    virtual int weather() const { return -1; }
    virtual void weather_heard(float rain, int strikes, int last_strike) { (void)rain, (void)strikes, (void)last_strike; }
    // For whoever finds out how a game does what a tool needs: what the
    // frame in hand was made from, as text, the game's own numbers (its
    // memory's words, its tables). A game held. Empty: nothing to tell
    virtual std::string report() const { return {}; }
    // Where the time of making a frame goes, part by part (eased over the
    // last frames): Motion Smooth's check (F9). Empty: not told
    virtual std::string times() const { return {}; }
    // While the game plays: whether its frames are made ahead, on a thread
    // of their own, frame() giving the newest made (and waiting only for one
    // made as asked, when what is asked changed); off, made when asked for
    // With smooth, the last few made wait their turn and frame() gives the oldest.
    virtual void ahead(bool on, bool smooth = false) { (void)on; (void)smooth; }
    // What the keys and the devices do, a line each, for whoever shows them
    virtual std::vector<std::string> keys() const = 0;
    // What a player may set of the game (settings.h), with the values they
    // have now: before the game starts too. And one of them set, by its id
    // (the frame in hand is given again, made with it). false: no such
    // setting, or not a value it may have
    virtual std::vector<Setting> settings() const = 0;
    virtual bool set(const std::string& id, int value) = 0;
    // The pages of a menu that the game keeps by itself (settings.h): their
    // names, one's rows as they are now, the window the game has over them
    // (not `on`: none), and what a menu asks of the game about them
    virtual std::vector<std::string> pages() const { return {}; }
    virtual std::vector<Row> rows(int page) const { (void)page; return {}; }
    virtual Prompt prompt() const { return {}; }
    virtual void ask(const Ask& what) { (void)what; }
    // While a menu is shown, in the place of controls() and as often: the
    // game's own devices are read for those pages and nothing of them
    // reaches the game. What they say to the menu comes back (a wheel's hat
    // and buttons, when the window is in front)
    virtual std::vector<Menu::Key> in_menu(bool in_front) { (void)in_front; return {}; }
    // The newest frame, if there is one the last call did not give (or the
    // same one again when what is asked of the pack changed). false: `out`
    // is left as it was
    virtual bool frame(PackUse pack, Frame& out) = 0;
    // As Source's
    virtual std::vector<Image> take_images() = 0;
    // Before the program ends: the game stops and what it keeps is written
    virtual void stop() = 0;
};

// Drawings of the renderer's own a game may ask for (Game::touches, the
// game API's NICO_TOUCH_*): a planet or station's night side with its
// lights, the scenery fading into the dark ahead, the renderer's own space
// behind, the films' look in space, explosions drawn anew, the light of what
// glows, glossy black, sand, the sea drawn anew
enum Touch : uint32_t {
    TouchNightLights = 1u << 0,
    TouchDarkAhead = 1u << 1,
    TouchSpaceBackdrop = 1u << 2,
    TouchSpaceLook = 1u << 3,
    TouchExplosions = 1u << 4,
    TouchGlowLight = 1u << 5,
    TouchGlossyBlack = 1u << 6,
    TouchSand = 1u << 7,
    TouchFillGaps = 1u << 8,
    TouchRelief = 1u << 9,
    TouchWater = 1u << 10,
};
// The extras a game starts with (Game::extras, NICO_EXTRAS_*)
enum ExtrasOn : uint32_t {
    ExtrasAll = 1u << 0,
    ExtrasNightSky = 1u << 1,
    ExtrasShafts = 1u << 2,
    ExtrasFixedClouds = 1u << 3,
    ExtrasHaze = 1u << 4,
    ExtrasBloom = 1u << 5,
    ExtrasShadows = 1u << 6,
    ExtrasOcclusion = 1u << 7,
    ExtrasSun = 1u << 8,
    ExtrasHdr = 1u << 9,
    ExtrasRayTracing = 1u << 10,
    ExtrasSoft = 1u << 11,
    ExtrasRim = 1u << 12,
    ExtrasSharpen = 1u << 13,
    ExtrasExplosions = 1u << 14,
    ExtrasWater = 1u << 15,
};

// A game the engine has an adapter for: one compiled into it, or one of a
// game's module it loaded (host/game_module.h)
struct Game {
    const char* name;   // "Sega Rally 2"
    const char* id;     // "sr2": in file names and options
    const char* repo;   // its folder's name, where nothing says otherwise
    const char* exe;    // the game's own program: what tells its folder from another game's
    std::function<std::unique_ptr<Source>()> source;
    // What a renderer may add to the game's frames that the game did not
    // draw (shadows, haze, a glow) is on where a player never said: it was
    // made for this game (ExtrasOn: which). 0: off until a player turns them on
    uint32_t extras = 0;
    // What it asks of the renderer's own drawing (Touch): the Effects page
    // lists the switch of such a drawing for a game that asks for it alone
    uint32_t touches = 0;
    // Its frames can go by the screen's refreshes (Live::by_refresh)
    bool refreshes = false;
};

}   // namespace nico
