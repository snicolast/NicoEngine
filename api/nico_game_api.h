/* Nico Engine's game API, version 15: what a game gives the engine.
 *
 * A game is a module: its own code, built by NicoLauncher on the player's
 * PC with the player's own ROM, that the engine loads and talks to through
 * this header alone. Only plain C crosses it (functions, structs of numbers
 * and fixed arrays, strings that live as long as the call): no C++ class,
 * no STL container, no exception. So a game can be a DLL the engine loads,
 * or code compiled into the engine, the same way.
 *
 * The engine knows no game: nothing in it is named after one (no SR2_,
 * SWT_ or LW_ switch, no game's effect by its name). A game says what it
 * needs through these pieces; the engine gives the same to every game.
 *
 * The engine's host (host/game_table.h) calls a game's table from version
 * 2 on: its life, its controls, its settings and its switches. From version
 * 6 its frames cross here too, as views of the board adapter's Nico Frame
 * (NicoFrameView): the adapter is compiled into the game's module from the
 * engine the game keeps, and gives its snapshots (NicoSource) and the
 * frames of the game running (NicoLiveFrames). Version 7 adds the lever
 * module (NICO_MODULE_LEVER: its buttons, and what it needs of the game,
 * NicoLeverNeeds). Version 8 adds the renderer's own rules for a surface
 * (NICO_MAT_SURFACE: NicoSurface) and the dark a world fades into ahead
 * (NicoFrameView::dark_far). Version 9 adds space: a world with no
 * ground (NicoFrameView::space) and the game's star field, which a
 * renderer may draw anew (starfield, starfield_axes). Version 10 adds a
 * particle's kind (NicoParticle in a NICO_MAT_PARTICLE material's surface
 * bits), the remade explosions, and which drawings the player has on
 * (NicoHost::touches_on). Version 11 adds lights given off by what glows
 * (NicoFrameView::glows) and two surfaces: glossy black and sand
 * (NICO_SURFACE_GLOSSY_BLACK, NICO_SURFACE_SAND). Version 12 lets the right
 * end of a HUD band go lower as it goes out (NicoFrameView::band_right_down)
 * and any number of bands. Version 13 adds a sky with clouds in the place of
 * a sky dome the game leaves out (NicoFrameView::open_sky), the gaps between
 * pieces of scenery filled (NICO_TOUCH_FILL_GAPS), and which of the
 * renderer's extras a game starts with (NicoGame::extras, NICO_EXTRAS_*).
 * Version 14 adds surface relief (NICO_TOUCH_RELIEF) and more of a game's
 * calibration (NicoLook: the occlusion by the size of its worlds, the
 * saturation a player starts with). Version 17 adds which of its experiences
 * a game is played as (NicoGame::experience) and the calibration of the
 * distance haze (NicoLook), version 18 how much of it stays by the horizon
 * (NicoLook::haze_low), version 19 whether its 2D starts smoothed or as the
 * board drew it (NicoLook::smooth_2d), version 20 a game begun by the main
 * menu's PLAY (NicoGame::begin_game, in_game), version 21 the size of its
 * world and the sun's shadows of a game that painted its own (NicoLook:
 * metre, painted_shadow, shadow_daylight, sun_held). Version 22 adds optional mesh data to a frame.
 * Version 23 adds tracked scenery instances, version 24 the way back to the
 * main menu from a game half way (NicoGame::go_home), version 25 the two
 * planes of the picture over the views (NicoFrameView::over_upper,
 * over_lower), version 26 a game whose frames go by the screen's refreshes
 * (NicoGame::by_refresh, refreshed), version 27 a lower plane that is a
 * thing by itself, where it belongs in a wide picture
 * (NicoFrameView::over_lower_once, over_lower_across), version 28 the
 * cabinet's own names of its guns' recoil, for the programs that fire a
 * light gun's (NicoGame::gun_outputs_recoil), version 29 the sea drawn
 * anew (NICO_SURFACE_WATER, NICO_TOUCH_WATER) and a place with air of its
 * own (NICO_CLEAR_AIR), version 30 the sky as a model of the world
 * (NICO_SURFACE_SKY). A game
 * says the version it keeps in its docs/NICOENGINE.md, in its
 * nico_game.cmake (NICO_GAME_API) and in NicoGameInfo::api_version.
 * docs/GAME_API.md tells what changed.
 */
#ifndef NICO_GAME_API_H
#define NICO_GAME_API_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NICO_GAME_API_VERSION 30

#if defined(_WIN32) && defined(NICO_GAME_MODULE)
#define NICO_GAME_EXPORT __declspec(dllexport)
#else
#define NICO_GAME_EXPORT
#endif

/* ---- 1. Identity ------------------------------------------------------- */

typedef struct NicoGameInfo {
    uint32_t api_version;   /* NICO_GAME_API_VERSION the game was written for */
    const char* name;       /* "The Lost World" */
    const char* id;         /* "lw": small letters and digits, in file names and settings */
    const char* repo;       /* its repository's name: "LostWorldNative" */
    const char* exe;        /* its own program, which tells its folder from another game's */
    const char* board;      /* "model3": the adapter the engine reads its frames with */
} NicoGameInfo;

/* ---- 4. Material traits ------------------------------------------------ */
/* What a surface is, as the game knows it: the same bits as nico::Material
 * (frame/nico_frame.h; tests/frame_test.cpp checks they agree). A game
 * marks its surfaces with these, never with flags of its own the engine
 * would have to learn */
enum {
    NICO_MAT_TEXTURED = 1u << 0,
    NICO_MAT_CUTOUT = 1u << 1,
    NICO_MAT_SEE_THROUGH = 1u << 2,
    NICO_MAT_MIRROR_U = 1u << 3,
    NICO_MAT_MIRROR_V = 1u << 4,
    NICO_MAT_SELF_LIT = 1u << 5,
    NICO_MAT_OWN_SHADE = 1u << 6,
    NICO_MAT_SHINY = 1u << 7,
    NICO_MAT_SMOOTH_U = 1u << 9,
    NICO_MAT_SMOOTH_V = 1u << 10,
    NICO_MAT_NEGATIVE = 1u << 11,
    NICO_MAT_BRIGHT = 1u << 12,
    NICO_MAT_LAYERED = 1u << 13,          /* a decal lying on another surface: drawn in front of it */
    NICO_MAT_IN_WORLD = 1u << 16,
    NICO_MAT_BODYWORK = 1u << 17,
    NICO_MAT_ACTOR = 1u << 18,
    NICO_MAT_NO_SHADOW = 1u << 19,        /* receives none */
    NICO_MAT_DRAWN_SHADOW = 1u << 20,     /* a dark patch in the place of a shadow */
    NICO_MAT_PARTICLE = 1u << 21,         /* drawn by a rule of the renderer's (NicoParticle) */
    NICO_MAT_CASTS_NO_SHADOW = 1u << 22,  /* casts none: light, not a thing */
    NICO_MAT_RAIN = 1u << 23,             /* the game's own rain: a renderer's rain may fall in its place */
};
/* From version 8: the renderer's own rule for drawing a surface, in bits
 * 24 to 27 of NicoMaterial::flags (NicoSurface; 0: none). A game of an
 * older version leaves them 0 */
#define NICO_MAT_SURFACE_SHIFT 24
#define NICO_MAT_SURFACE_MASK (15u << NICO_MAT_SURFACE_SHIFT)

/* Scenery that has just come into the distance: how much it is still
 * dissolved into what is behind it, 15 (wholly) falling to 0. From version 16 on */
#define NICO_MAT_APPEARS_SHIFT 28
#define NICO_MAT_APPEARS_MASK (15u << NICO_MAT_APPEARS_SHIFT)

/* What rule of its own the renderer draws a surface by, beside its traits.
 * A new rule is added here, for every game */
typedef enum NicoSurface {
    NICO_SURFACE_NONE = 0,
    /* a world seen from space: a sunlit half, a night half nearly black
     * with a thin lit limb, and specks of warm light in the darker texels
     * of the night half (cities, trenches) */
    NICO_SURFACE_NIGHT_LIGHTS = 1,
    /* From version 11: black that shines, armour or a helmet: on its dark
     * texels a highlight of the scene's key light and the room reflected at
     * grazing angles (a cool light from above, dark below); the lighter
     * texels keep their look. _HARD is shinier and sharper (a helmet) */
    NICO_SURFACE_GLOSSY_BLACK = 2,
    NICO_SURFACE_GLOSSY_BLACK_HARD = 3,
    /* From version 11: a desert's sand: wind ripples and fine grain in the
     * texture's space, a slow change of colour over the dunes, less of the
     * glare of a self-lit polygon */
    NICO_SURFACE_SAND = 4,
    /* From version 29: the sea drawn anew: the sky and the scenery mirrored
     * in it, the sun's glitter, foam. A mesh of its own, which the engine's
     * frame/water.h makes: a vertex's uv is its place along the world's x and
     * z in metres, its shade the seconds its waves are at, its colour the
     * water's own; the material's texture word the colours of the sky it
     * mirrors (RGB565, by the horizon and, in the upper half, overhead), its
     * specular the seconds since the frame before */
    NICO_SURFACE_WATER = 8,
    /* From version 30: the sky itself, where the game draws it as a model
     * around the eye: no sun and no shadow falls on it, and it casts none.
     * An older host draws it as any other surface */
    NICO_SURFACE_SKY = 9,
} NicoSurface;

/* The renderer's own drawings a game asks for (NicoGame::touches, from
 * version 8): the night side of a NICO_SURFACE_NIGHT_LIGHTS surface with its
 * lights, the scenery fading into the dark ahead (NicoFrameView::dark_far) */
enum { NICO_TOUCH_NIGHT_LIGHTS = 1u << 0, NICO_TOUCH_DARK_AHEAD = 1u << 1 };
/* From version 9: the renderer's own space in place of the game's star field
 * (NicoFrameView::starfield), and the look of the films in space (grey hulls,
 * the glow of the dark, their grade; NicoFrameView::space) */
enum { NICO_TOUCH_SPACE_BACKDROP = 1u << 2, NICO_TOUCH_SPACE_LOOK = 1u << 3 };
/* From version 10: explosions drawn anew, as particles of NICO_PARTICLE_FIRE
 * the game adds in place of its own sprites while the player has it on
 * (NicoHost::touches_on) */
enum { NICO_TOUCH_EXPLOSIONS = 1u << 4 };
/* From version 11: what glows lights what is near it (NicoFrameView::glows);
 * NICO_SURFACE_GLOSSY_BLACK's shine; NICO_SURFACE_SAND's ripples */
enum { NICO_TOUCH_GLOW_LIGHT = 1u << 5, NICO_TOUCH_GLOSSY_BLACK = 1u << 6, NICO_TOUCH_SAND = 1u << 7 };
/* From version 13: thin gaps between the pieces the scenery is built of,
 * which let what is behind through as flickering lines, filled */
enum { NICO_TOUCH_FILL_GAPS = 1u << 8 };
/* From version 14: the textures' light and dark read as relief under the
 * light, near the camera (NicoLook::relief_reach) */
enum { NICO_TOUCH_RELIEF = 1u << 9 };
/* From version 29: the sea drawn anew, in the place of the game's own while
 * the player has it on (NicoHost::touches_on) */
enum { NICO_TOUCH_WATER = 1u << 10 };

/* NicoGame::extras: the renderer's extras a game starts with where a player
 * never said. NICO_EXTRAS_ALL: those of nico::Extras::all() (any nonzero
 * value before version 13); from version 13 also the night sky behind dark
 * worlds and the sun's shafts. FIXED_CLOUDS keeps the clouds on the
 * panorama as the horizon scrolls. HAZE: the distance haze alone, for a game
 * that starts with no other. Older hosts ignore those two bits. From version
 * 21, for such a game too, each alone: BLOOM (Medium), SHADOWS (the sun's),
 * OCCLUSION (ambient), SUN and HDR (HDR lighting; a host of before it
 * ignores the bit). From version 23, each alone too, and ignored by a host
 * of before them: RAY_TRACING (the shadows and the occlusion, on a card that
 * traces rays), SOFT (soft particles), RIM (rim light), SHARPEN and
 * EXPLOSIONS (NICO_TOUCH_EXPLOSIONS, which the game has to ask for too).
 * From version 29, as those: WATER (NICO_TOUCH_WATER). */
enum {
    NICO_EXTRAS_ALL = 1u << 0, NICO_EXTRAS_NIGHT_SKY = 1u << 1,
    NICO_EXTRAS_SHAFTS = 1u << 2, NICO_EXTRAS_FIXED_CLOUDS = 1u << 3,
    NICO_EXTRAS_HAZE = 1u << 4, NICO_EXTRAS_BLOOM = 1u << 5,
    NICO_EXTRAS_SHADOWS = 1u << 6, NICO_EXTRAS_OCCLUSION = 1u << 7,
    NICO_EXTRAS_SUN = 1u << 8, NICO_EXTRAS_HDR = 1u << 9,
    NICO_EXTRAS_RAY_TRACING = 1u << 10, NICO_EXTRAS_SOFT = 1u << 11,
    NICO_EXTRAS_RIM = 1u << 12, NICO_EXTRAS_SHARPEN = 1u << 13,
    NICO_EXTRAS_EXPLOSIONS = 1u << 14, NICO_EXTRAS_WATER = 1u << 15
};

/* NicoFrameView::space, from version 9. CLEAR_AIR, from version 29: the place
 * has air of its own, and no distance haze is laid over it whatever the
 * player has on */
enum { NICO_SPACE_WORLD = 1u << 0, NICO_CLEAR_AIR = 1u << 1 };

/* What kind of particle a NICO_MAT_PARTICLE surface is: the renderer draws
 * each kind its own way. A new kind is added here, for every game. From
 * version 10 the kind is in the material's surface bits (NICO_MAT_SURFACE_MASK;
 * 0: dust, as before). NICO_PARTICLE_FIRE is an explosion's: the texture word
 * says what part of it (bits 0-1: 0 the fireball, 1 a spark, 2 a puff of
 * smoke, 3 a piece of hull) and a seed (bits 8-23); the vertex's shade how old
 * it is (0..1), the specular the fireball's radius, a spark's brightness, a
 * puff's size or a piece's heat */
typedef enum NicoParticle {
    NICO_PARTICLE_DUST = 1,   /* a puff of dust or spray behind a wheel */
    NICO_PARTICLE_SMOKE = 2,
    NICO_PARTICLE_FIRE = 3,   /* an explosion's flame */
    NICO_PARTICLE_RAIN = 4,
} NicoParticle;

/* ---- 6. Wide screen and HUD -------------------------------------------- */
/* The side of a wider picture a part of the HUD goes out with */
typedef enum NicoSide { NICO_SIDE_STAYS = 0, NICO_SIDE_LEFT = -1, NICO_SIDE_RIGHT = 1 } NicoSide;

/* ---- 10. Control modules ----------------------------------------------- */
/* The devices are the engine's: it reads them, sets them up and shows their
 * pages, the same for every game. A game says which modules it is played
 * with and gets their state each frame; what it asks back (a wheel's force,
 * a gun's or a pad's rumble) goes through NicoHost */
enum {
    NICO_MODULE_PAD = 1u << 0,     /* gamepads and the keyboard */
    NICO_MODULE_WHEEL = 1u << 1,   /* a steering wheel, its pedals and force feedback */
    NICO_MODULE_GUN = 1u << 2,     /* light guns: the mouse, a pad's stick, a gun */
    NICO_MODULE_LEVER = 1u << 3,   /* a flight yoke or a lever */
};

#define NICO_PLAYERS 2

typedef struct NicoPadState {
    float stick[2][2];      /* left and right, x and y, -1..1 */
    float trigger[2];       /* left and right, 0..1 */
    uint32_t down;          /* buttons by position: bit n is nico::Pad::Button n */
    uint32_t pressed;       /* ... just pressed this frame */
} NicoPadState;

typedef struct NicoWheelState {
    int present;
    float turn;             /* -1 (all the way left) .. 1 */
    float pedal[3];         /* throttle, brake, clutch: 0..1 */
    uint32_t buttons;       /* gear paddles, shifter and the wheel's buttons */
    int gear;               /* an H shifter's gear (0: neutral, -1: reverse), or 0 */
} NicoWheelState;

typedef struct NicoGunState {
    int present;
    float aim[2];           /* across and down the game's own screen, 0..1 (beyond: the sides of a wider picture, or off it) */
    int aims;               /* nonzero: aimed anew this frame (zero: the gun stays where the game has it) */
    int trigger, reload;    /* held */
    int join;               /* its player asks to join a game in progress: a credit and START, as the game gives them */
} NicoGunState;

/* A cabinet's own buttons, whatever it is played with: held */
typedef struct NicoCabinet {
    int coin[2], start[2];
    int test, service;
} NicoCabinet;

typedef struct NicoControls {
    uint32_t modules;       /* the ones the engine has state for this frame */
    NicoCabinet cabinet;
    NicoPadState pad[NICO_PLAYERS];
    NicoWheelState wheel;
    NicoGunState gun[NICO_PLAYERS];
    float lever[2];         /* NICO_MODULE_LEVER: where it is held, across and down, -1..1 (0: let go) */
    int keys_held;          /* nonzero: the game may read keys through NicoHost::key_down */
    /* From version 7 on (the engine gives them to a game whose
     * NicoGameInfo::api_version is 7 or more; an older game's struct ends
     * before them). NICO_MODULE_LEVER: its buttons held, bit n the game's
     * button n (NicoLeverNeeds::button), and a pad's coin and START, pressed
     * just now (the game holds each for a moment, as it does a credit) */
    uint32_t lever_buttons;
    int lever_coin, lever_start;
} NicoControls;

/* What the gun module needs from the game at each step (NICO_MODULE_GUN):
 * who is in a game, how far beyond its screen the guns reach, and what there
 * is to shoot at, for a pad's aim assist */
#define NICO_TARGETS 32
typedef struct NicoGunNeeds {
    int playing[NICO_PLAYERS];
    float reach;            /* beyond each side of the game's screen, as a fraction of its width (0: its own 4:3) */
    size_t target_count;    /* at most NICO_TARGETS */
    float target[NICO_TARGETS][4];   /* boxes across and down the game's screen, 0..1: x0, y0, x1, y1 */
} NicoGunNeeds;

/* What the lever module needs from the game (NICO_MODULE_LEVER, version
 * 7), whenever the engine asks (at each step, and for its menus): how wide
 * the game's view is now and how far the lever takes its sight there, for
 * the mouse, which holds the lever where its sight meets the pointer; the
 * shape of its screen, for a pad's sticks, which move the sight as many
 * pixels up as across; and its buttons' names, in the menus and the lines
 * of what each control does. A pad's first two buttons give a jolt each as
 * they are pressed; what the lever feels besides goes through
 * NicoHost::rumble (player 0: the pad that flies) */
#define NICO_LEVER_BUTTONS 3
typedef struct NicoLeverNeeds {
    float wide;             /* how much wider than its screen the game's view is now (1: as wide) */
    float travel;           /* the lever's whole travel takes the sight over 1 / travel of the view (0: the mouse does not aim) */
    float aspect;           /* the game's screen, its width over its height */
    size_t button_count;    /* at most NICO_LEVER_BUTTONS */
    const char* button[NICO_LEVER_BUTTONS];   /* their names ("Trigger"), living as long as the game */
} NicoLeverNeeds;

/* The light guns' force feedback (version 4): what a game shows of its
 * players for the programs that fire a light gun's recoil and rumble (Hook
 * Of The Reaper, QMamehook), which the engine speaks to as MAME does (its
 * network outputs, with DemulShooter's names: modules/light_gun_outputs.h).
 * A game played with the light guns gives it at each of its frames, on its
 * own thread, through NicoHost::gun_outputs; the engine turns it into the
 * recoil at each bullet, a jolt at each life lost, the lives and the START
 * lamps, as the players turn it on. What it shows beyond those: */
enum {
    NICO_OUTPUTS_SHOTS = 1u << 0,     /* shots: the recoil follows the bullets the game counts */
    NICO_OUTPUTS_AMMO = 1u << 1,      /* ammo: the bullets in each gun; without SHOTS the recoil follows their fall */
    NICO_OUTPUTS_CREDITS = 1u << 2,   /* credits */
};

typedef struct NicoGunOutputs {
    int status[NICO_PLAYERS];   /* 0 not playing, 1 playing, 2 on its CONTINUE screen */
    int lives[NICO_PLAYERS];    /* lives (or shield) left */
    int shots[NICO_PLAYERS];    /* NICO_OUTPUTS_SHOTS: bullets fired, as the game counts them (they only go up; a fall: counted anew) */
    int ammo[NICO_PLAYERS];     /* NICO_OUTPUTS_AMMO: bullets in the gun */
    int lamp[NICO_PLAYERS];     /* the cabinet's START lamps: nonzero, lit */
    int credits;                /* NICO_OUTPUTS_CREDITS */
    int jumped;                 /* nonzero: a game state was put back since the last frame (no shot or hit read from the jump) */
} NicoGunOutputs;

/* How a pad's buttons are named and drawn (version 5): as on an Xbox pad (A,
 * B, LB, RT) or as on a PlayStation pad (cross, circle, L1, R2). The buttons
 * are positions: NicoPadState's bit 0 is A on the one and the cross on the
 * other. What the players see now: as they chose (the engine's Button
 * prompts), or as the pad in their hands has them (NicoHost::pad_style) */
typedef enum NicoPadStyle { NICO_PAD_XBOX = 0, NICO_PAD_PLAYSTATION = 1 } NicoPadStyle;

/* ---- 11. Settings ------------------------------------------------------ */
typedef enum NicoSettingKind {
    NICO_SETTING_SWITCH = 0, NICO_SETTING_CHOICE = 1, NICO_SETTING_LEVEL = 2,
    NICO_SETTING_KEY = 3,         /* a key, by its Windows virtual-key code; 0: none */
    NICO_SETTING_PAD_INPUT = 4,   /* a pad's button (NicoPadState's bit numbers), then its two triggers; -1: none */
} NicoSettingKind;

typedef struct NicoSetting {
    const char* id;         /* small letters, digits and '_' */
    const char* group;      /* the menu page it is on */
    const char* label;
    NicoSettingKind kind;
    int value, least, most, step;
    const char* const* choices;   /* NICO_SETTING_CHOICE: `most + 1` labels */
    int initial;            /* its value when nothing was ever set */
    int fixed;              /* nonzero: listed and never changed (a key that is always that key) */
    const char* hint;       /* a line about it, shown while it is chosen ("": none) */
    const char* unit;       /* NICO_SETTING_LEVEL: what follows the number, "%" ("": none) */
} NicoSetting;

/* One of the engine's own settings as a game would have it start (version
 * 15, NicoGame::setting_starts): its id, as the menu lists it, and the value */
typedef struct NicoSettingStart {
    const char* id;
    int value;
} NicoSettingStart;

/* ---- Debugging switches ------------------------------------------------ */
/* The game's switches for whoever studies it (today, environment variables
 * named after each game): one table the engine lists and sets, named by
 * the game, never known by the engine */
typedef struct NicoSwitch {
    const char* name;
    const char* about;
    int value;
} NicoSwitch;

/* ---- 13. Weather (version 3) ------------------------------------------- */
/* The weather the renderer lays over a game's light outdoors (not the
 * cabinet's): one the game asks for, when the player leaves the Effects
 * page's Weather to the game. NICO_WEATHER_OWN: the game's light as it is */
typedef enum NicoWeather {
    NICO_WEATHER_OWN = -1,
    NICO_WEATHER_SUNNY = 0,
    NICO_WEATHER_CLOUDY = 1,
    NICO_WEATHER_FOG = 2,
    NICO_WEATHER_RAIN = 3,
    NICO_WEATHER_STORM = 4
} NicoWeather;

/* What of the renderer's weather a game hears: how much of its rain falls
 * now (0..1) and the lightning strikes begun so far, with the last one's
 * id (for its thunder; -1: none yet) */
typedef struct NicoWeatherHeard {
    float rain;
    int strikes;
    int last_strike;
} NicoWeatherHeard;

/* ---- 2. 3. 5. 6. Frames (version 6) ------------------------------------ */
/* A frame crosses as a view of the board adapter's Nico Frame
 * (frame/nico_frame.h, docs/NICO_FRAME.md, where each member is told): a
 * pointer and a count for each of its lists. What a view points to is the
 * module's, and stays as it is until the next call that gives a view of the
 * same kind (or its source closes): the engine copies what it keeps, and
 * frees nothing of it. The structs of numbers are laid out as the engine's
 * own (tests/frame_view_test.cpp checks they agree), so a list of them is
 * copied whole; a bool of the engine's is a uint8_t here, 0 or 1 */
#define NICO_NO_INDEX 0xFFFFFFFFu

typedef struct NicoRange { uint32_t first, count; } NicoRange;

typedef struct NicoVertex {
    float pos[3];
    float normal[3];
    float uv[2];
    uint32_t color;         /* RGBA, 8 bits each, red in the low byte */
    uint32_t material;      /* index in the frame's materials */
    float shade;
    uint32_t source;        /* the adapter's number for it (NICO_NO_INDEX: none) */
    float moved[3];         /* how far it went since the frame before (Motion Smooth) */
} NicoVertex;

typedef struct NicoMaterial {
    uint32_t flags;         /* NICO_MAT_* */
    uint32_t texture;       /* the adapter's name for its texture */
    uint32_t replacement;   /* the pack's picture drawn in its place (NicoImage::slot), 0: none */
    float fog, specular;
    uint8_t shininess;      /* 0 the widest to 3 */
} NicoMaterial;

typedef struct NicoFog {
    float color[3];
    float density, start, ambient;
    float behind, behind_fade;
} NicoFog;

typedef struct NicoLamp {
    float color[3];
    float centre[2], radius[2];
    float start, extent;
    float fog_color[3];
    float fog_strength;
} NicoLamp;

/* What a camera that leaves the game's does with a view */
typedef enum NicoViewRole {
    NICO_VIEW_WORLD = 0,
    NICO_VIEW_WITH_WORLD = 1,   /* drawn apart, in the world's space (a car in a view of its own) */
    NICO_VIEW_BACKDROP = 2,     /* infinitely far away: turns with the camera */
    NICO_VIEW_OVERLAY = 3       /* over the picture (the HUD): stays */
} NicoViewRole;

typedef struct NicoView {
    uint8_t role;           /* NicoViewRole */
    int32_t layer;
    float x, y, w, h;       /* on the screen, origin top left */
    float lens[4];
    float light[3];
    float light_strength, ambient;
    NicoFog fog;
    NicoLamp lamp;
    float world_axes[9];
    float eye[3];
    uint8_t game_space;
    float game_origin[3];
    float game_axes[9];
    float ground, reach;
    NicoRange opaque, translucent, culled;
    float game_eye[3];
    uint32_t source;
} NicoView;

typedef struct NicoModel {
    uint32_t view, id, key, polygons;
    float origin[3];
    float axes[9];
    NicoRange opaque, translucent, culled;
    float moved[3];
    uint8_t hidden;
} NicoModel;

typedef struct NicoBand { float y0, y1, left, right; } NicoBand;

typedef struct NicoLetter {
    uint16_t x, y, glyph;
    uint32_t top, bottom, edge;   /* 0xAARRGGBB */
} NicoLetter;

typedef struct NicoPlaced {
    float x, y, w, h;
    uint32_t image;         /* the NicoImage (NICO_IMAGE_SCREEN) of that slot */
    int32_t behind;
    size_t only_count;      /* 0: all of it is drawn */
    const uint8_t* only;
    size_t blocks_count;
    const uint16_t* blocks;
    size_t numbered_count;
    const uint8_t* numbered;
    uint32_t segments;
    uint8_t lit_to;
} NicoPlaced;

#define NICO_SKY_BANDS 32
#define NICO_SKIES 8
typedef struct NicoDrawnSky {
    uint32_t clear[NICO_SKY_BANDS], lit[NICO_SKY_BANDS];   /* 0xAARRGGBB, from the top */
    uint8_t upper;
    uint32_t image;
    uint8_t picture;
} NicoDrawnSky;

/* A light given off by what glows (from version 11): a segment from a to b
 * in the world view's space (a == b: a point), lighting what is near it,
 * falling to half at `radius` from its nearest point, and how strong */
#define NICO_MAX_GLOWS 8
typedef struct NicoGlow {
    float a[3], b[3];
    float color[3];
    float radius;
    float strength;
} NicoGlow;

/* The parts a frame shares with the frames made after it, while they stay
 * the same (the pictures behind and over the views, the drawn skies, the
 * scroll of the picture behind, the texture memory). `serial` names one: a
 * part given again with the same serial is the same as before, and the
 * engine keeps the copy it made of it. 0: copied each time */
typedef struct NicoPicture {
    uint64_t serial;
    uint32_t w, h;
    const uint32_t* pixels;   /* rows from the top, 0xAARRGGBB */
} NicoPicture;

typedef struct NicoSkies {
    uint64_t serial;
    size_t sky_count;         /* NICO_SKIES at most */
    const NicoDrawnSky* skies;
    uint32_t w, h;
    const uint32_t* at;       /* w by h */
    float fade[2][3];
} NicoSkies;

typedef struct NicoScroll {
    uint64_t serial;
    uint64_t number;
    size_t row_count;
    const int32_t* rows;      /* layer, x, y of each row */
} NicoScroll;

typedef struct NicoTexels {
    uint64_t serial;
    uint32_t w, h;
    const uint16_t* data;
} NicoTexels;

/* Optional acceleration data for a frame. The vertices remain authoritative.
 * Under a given serial, corners form an append-only array whose published
 * prefix is immutable. The other two lists describe just this frame.
 * Each pose stores two affine transforms (column-major, 3 rows, 4 columns).
 * One entry per triangle, in the order of the frame's original vertices.
 * A corner of UINT32_MAX means use the three vertices verbatim. Otherwise
 * bits 0..29 name the first corner of a four-corner polygon, bit 30 selects
 * triangle 0,2,3 and bit 31 flips its normals. Previous is UINT32_MAX for a
 * still triangle, zero for literal history, or a mask of the corners that
 * take the earlier matrix (bits 0..2). */
typedef struct NicoMeshCorner { float pos[3], nrm[3], u, v, shade; } NicoMeshCorner;
typedef struct NicoMeshPose { float current[12], previous[12], inv_scale; } NicoMeshPose;
typedef struct NicoMeshTriangle { uint32_t corner, pose, previous; } NicoMeshTriangle;
typedef struct NicoMeshView {
    uint64_t serial;
    uint32_t corner_count, pose_count, triangle_count;
    const NicoMeshCorner* corners;
    const NicoMeshPose* poses;
    const NicoMeshTriangle* triangles;
} NicoMeshView;

/* A static placement in a tracked world. The handle is the pair
 * (world, id) within one live session. A placement may outlive its draw.
 * model_index is UINT32_MAX in that case. Do not draw it again from here.
 * transform holds three columns of the scaled local basis, then the origin,
 * in tracked space. Use the affine transform NicoInstanceView::display to place it
 * in the displayed world's coordinates, including the atmosphere correction. */
typedef struct NicoSceneryInstance {
    uint64_t id, first, previous, last;
    uint32_t model, model_index, observations, flags;
    float transform[12];
} NicoSceneryInstance;
#define NICO_INSTANCE_RETURNED 1u /* missed an observed scene, now present */
#define NICO_INSTANCE_RIGID   2u /* all this draw's triangles have one exact mesh pose in this view */
typedef struct NicoInstanceView {
    uint64_t world;
    size_t count;
    const NicoSceneryInstance* entries;
    float display[12];
} NicoInstanceView;

typedef struct NicoFrameView {
    uint64_t number, number_before;
    double ready;             /* seconds on the steady clock; 0: not said */
    float screen_w, screen_h;
    size_t polygons;
    size_t vertex_count;
    const NicoVertex* vertices;
    size_t material_count;
    const NicoMaterial* materials;
    size_t view_count;
    const NicoView* views;
    size_t model_count;
    const NicoModel* models;
    const NicoPicture* behind;   /* NULL: none (so for each of these) */
    const NicoPicture* over;
    const NicoSkies* skies;
    const NicoScroll* behind_scroll;
    float behind_moves, behind_turn;
    const NicoTexels* texels;
    size_t band_count;
    const NicoBand* bands;
    size_t letter_count;
    const NicoLetter* letters;
    size_t placed_count;
    const NicoPlaced* placed;
    float fade;
    /* From version 8 (0 in a frame of an older game): how far ahead of the
     * world's camera its scenery has faded into the dark, in the world
     * view's units (0: it does not). Scenery the game adds a stretch at a
     * time at its far end comes out of the dark there instead of popping up */
    float dark_far;
    /* From version 9 (0 in a frame of an older game). space: the world view
     * is in space (NICO_SPACE_WORLD: no ground, no haze, every thing casts
     * sun shadows), or has air of its own (NICO_CLEAR_AIR). starfield: the view that is the game's star field (its
     * index + 1; 0: none), and starfield_axes its x, y, z axes in view space
     * (three unit vectors): a renderer may draw its own sky turning with
     * them in that view's place */
    uint32_t space;
    uint32_t starfield;
    float starfield_axes[9];
    /* From version 11 (0 in a frame of an older game): the lights given off
     * by what glows in the world (a blade, a bolt, a fireball), the nearest
     * first, glow_count of them (NICO_MAX_GLOWS at most) */
    uint32_t glow_count;
    NicoGlow glows[NICO_MAX_GLOWS];
    /* From version 12 (NULL in a frame of an older game): how many rows lower
     * each band's right end goes as it goes out to the right, band_count of
     * them (NULL: none does). A band is taken by its own rows for its left
     * end and its middle, and by the rows it goes to for its right end */
    const float* band_right_down;
    /* From version 13 (0 in a frame of an older game): the game left its
     * world's sky dome out (open_sky nonzero), for the renderer to draw a sky
     * with drifting clouds in its place: open_sky_colours its colour at the
     * top, at the horizon, and the haze over the ground below the horizon
     * (three RGB, 0 to 1) */
    uint32_t open_sky;
    float open_sky_colours[9];
    NicoMeshView mesh;  /* From version 22. Zero serial if absent. */
    NicoInstanceView instances; /* From version 23. Zero world if absent. */
    /* From version 25 (NULL in a frame of an older game): the two planes
     * `over` is made of, the upper over the lower, both or neither. For a
     * frame whose bands are the upper plane's alone (a HUD) while the lower
     * one shows something that is not to part with them: it stays whole and
     * goes on to the sides of a wide picture */
    const NicoPicture* over_upper;
    const NicoPicture* over_lower;
    /* From version 27 (0 in a frame of an older game): over_lower_once
     * nonzero, what the lower plane has is a thing by itself (the points of
     * an enemy just brought down) and nothing of it goes on to the sides;
     * over_lower_across, how far to the right (below 0: to the left) it then
     * goes, in the screen's pixels, where the game kept it within its own
     * screen and it belongs beyond its sides in a wider picture */
    int32_t over_lower_once;
    float over_lower_across;
} NicoFrameView;

/* A picture of a pack, for the renderer to keep: a material's texture
 * (NicoMaterial::replacement), a part of the screen (NicoPlaced::image) or
 * the sheet of the screen's sharp letters */
typedef enum NicoImageUse { NICO_IMAGE_TEXTURE = 0, NICO_IMAGE_SCREEN = 1, NICO_IMAGE_LETTERS = 2 } NicoImageUse;
typedef struct NicoImage {
    uint32_t slot;
    int32_t w, h;
    const uint8_t* rgba;      /* rows from the top, 4 bytes a pixel */
    int32_t use;              /* NicoImageUse */
} NicoImage;

/* The game's calibration of the renderer's extras (its src/video/look.h;
 * nico::Look in frame/source.h tells each one) */
typedef struct NicoLook {
    float sun, self_lit, contrast, hdr_knee, hdr_least, sky_glow;
    float shadow_depth, shadow_range, shadow_indoors;
    float ao_radius, ao_low, ao_high, ao_traced;
    int32_t ao_actors, actors_solid, alpha_dlaa, lamp_turns;
    int32_t ao_rays, shadow_rays;
    /* From version 14 (an older game's are the engine's own) */
    float ao_share, ao_most, relief_reach, saturation;
    int32_t ao_traced_cap, ao_with_world;
    /* From version 17 (likewise) */
    float haze_most, haze_start, haze_reach, haze_sky, haze_backdrop;
    /* From version 18 (likewise) */
    float haze_low;
    /* From version 19 (likewise) */
    int32_t smooth_2d;
    /* From version 21 (likewise) */
    float metre, painted_shadow, shadow_daylight;
    float sun_held[3], sun_round, sun_height;
} NicoLook;

/* A thing the game places in its world by itself, from a table of its own
 * (nico::WorldObject): `kind` lives as long as the list it is in */
typedef struct NicoWorldObject {
    const char* kind;
    uint32_t type;
    float place[3];           /* in the game's own numbers */
    int32_t track;            /* -1: none */
    int32_t shown, off;
} NicoWorldObject;

/* The snapshots a game saves (F9: out/snap/snap_<frame>.bin), made into
 * frames: nico::Source (frame/source.h) tells what each call does. Each
 * table is one source, `self` its own; close lets go of it and the table */
typedef struct NicoSource {
    void* self;
    void (*close)(void* self);
    /* nonzero: found; else what is missing, in `note`, frames made all the same */
    int (*load_data)(void* self, const char* dir, char* note, size_t note_size);
    int (*set_texture_pack)(void* self, const char* dir, uint32_t slots);
    /* nonzero: opened; else why not, in `error`, and the one open stays */
    int (*open)(void* self, const char* path, char* error, size_t error_size);
    void (*wide)(void* self, float by);
    void (*skies)(void* self, int on);
    void (*lighting)(void* self, int sun, int shadows);
    void (*look)(void* self, NicoLook* out);
    void (*whole)(void* self, int on, int discarded);
    /* The open snapshot's frame (all zero: none open), made with what of
     * the pack is asked: its pictures in the place of the textures, its
     * letters and pictures in the 2D (nico::PackUse) */
    void (*frame)(void* self, int pack_textures, int pack_screen, NicoFrameView* out);
    /* The pack's pictures the frames made since the last call need: the count, the list in `out` */
    size_t (*take_images)(void* self, const NicoImage** out);
} NicoSource;

/* The frames of the game as it runs, made by the board's adapter as the
 * game closes each one (nico::Live's frame calls, frame/source.h). The
 * engine starts, holds and stops the game through NicoGame, and tells this
 * table when it has started it and before it stops it. Its calls are made
 * from the engine's own thread; the frames may be made ahead on one of the
 * module's. close lets go of it and the table */
/* ahead: 0 makes frames on request, 1 prepares the newest on a worker.
 * A player built together with its module may have the last few made wait
 * their turn, for Motion Smooth. Still nonzero for adapters that only know on/off. */
enum { NICO_AHEAD_SMOOTH = 3 };

typedef struct NicoLiveFrames {
    void* self;
    void (*close)(void* self);
    int (*set_texture_pack)(void* self, const char* dir, uint32_t slots);
    void (*started)(void* self);   /* NicoGame::start said it started */
    void (*stop)(void* self);      /* before NicoGame::stop: no frame is made from now on */
    void (*wide)(void* self, float by);
    void (*lighting)(void* self, int sun, int shadows);
    void (*whole)(void* self, int on, int discarded);
    void (*ahead)(void* self, int on);
    /* on: once no frame is being made, and none is until off (a setting of
     * the game is changed in between); again: the frame in hand is made
     * again, though nothing it is made from changed */
    void (*pause)(void* self, int on);
    void (*again)(void* self);
    int (*skies)(void* self);
    size_t (*objects)(void* self, const NicoWorldObject** out);
    /* Text that lives until the next call of the same ("": nothing to tell) */
    const char* (*report)(void* self);
    const char* (*times)(void* self);
    /* The next frame (newest unless smoothing), if one is available (or the
     * same again, when what is asked of the pack changed): nonzero, in `out` */
    int (*frame)(void* self, int pack_textures, int pack_screen, NicoFrameView* out);
    size_t (*take_images)(void* self, const NicoImage** out);
} NicoLiveFrames;

/* ---- What the engine gives the game ------------------------------------ */
typedef struct NicoHost {
    uint32_t api_version;
    void* self;
    void (*log)(void* self, const char* line);
    int (*key_down)(void* self, int virtual_key);
    /* A player's pads shake, the ones in that player's hands, as strongly
     * as the players set their vibration (low, high: 0..1 before that) */
    void (*rumble)(void* self, int player, float low, float high, float seconds);
    void (*wheel_force)(void* self, float constant, float spring, float damper);
    /* The folders: the game's data from the ROM, what it keeps between runs,
     * and the art packs NicoLauncher downloaded (none: "") */
    const char* data_dir;
    const char* save_dir;
    const char* pack_dir;
    /* From version 4 on (a game reads it only of a host whose api_version is
     * 4 or more; NULL: none). Each of the game's frames, on its own thread:
     * what it shows of its players for the light guns' force feedback, a game
     * whose table gives gun_outputs_game */
    void (*gun_outputs)(void* self, const NicoGunOutputs* now);
    /* From version 5 on (a game reads it only of a host whose api_version is
     * 5 or more). The style a game that writes or draws a pad's buttons
     * names them in now (NicoPadStyle). From any thread */
    int (*pad_style)(void* self);
    /* From version 10 on (a game reads it only of a host whose api_version
     * is 10 or more). Which of the renderer's drawings the game asks for the
     * player has on now (NICO_TOUCH_*): a game that replaces its own drawing
     * with what the renderer draws (its explosions) does so only then. From
     * any thread */
    uint32_t (*touches_on)(void* self);
} NicoHost;

/* ---- What the game gives the engine ------------------------------------ */
/* 8. its life, 9. its runtime hooks (inside the game: the engine sees none
 * of them; a game's own window and the engine are two hosts of the same
 * runtime), 10. 11. its controls and settings, 7. its packs. The frames
 * (pieces 2, 3, 5, 6) are made by the board's adapter (`board`), which reads
 * the game's scene builder (for the Model 3, R3DSceneBuilder with
 * instances() and R3DViewport::build_index, and R3DFrameState) inside the
 * game's module, and given through the tables of version 6 */
typedef struct NicoGame {
    const NicoGameInfo* info;
    /* 8. Life. start: nonzero when started; `error` holds why not */
    int (*start)(const NicoHost* host, char* error, size_t error_size);
    void (*hold)(int on);
    int (*shown)(void);          /* nonzero once it draws a picture */
    void (*stop)(void);          /* before the program ends: what it keeps is written */
    /* 10. Controls */
    uint32_t modules;            /* NICO_MODULE_*: what it is played with */
    void (*controls)(const NicoControls* now);
    void (*gun_needs)(NicoGunNeeds* out);                    /* NICO_MODULE_GUN; NULL: nobody playing, no targets */
    size_t (*key_help)(const char** lines, size_t most);   /* what each control does, a line each */
    /* 11. Settings: the count, and one by its place; set by id (nonzero: taken) */
    size_t (*setting_count)(void);
    int (*setting)(size_t index, NicoSetting* out);
    int (*set)(const char* id, int value);
    /* Debugging switches */
    size_t (*switch_count)(void);
    int (*get_switch)(size_t index, NicoSwitch* out);
    int (*set_switch)(const char* name, int value);
    /* 7. Packs: the game reads its art packs itself, in the common format
     * (pictures by the hash of the texture they stand for), from
     * NicoHost::pack_dir. Nonzero: a pack is in use */
    int (*pack_active)(void);
    /* 13. Weather, from version 3 on (the engine reads these members only of
     * a game whose NicoGameInfo::api_version is 3 or more; NULL: none).
     * weather: the one the game asks for now (NicoWeather); weather_heard:
     * after each picture, what of it is heard, for the game's own sound */
    int (*weather)(void);
    void (*weather_heard)(const NicoWeatherHeard* now);
    /* 10. The light guns' force feedback, from version 4 on (read only of a
     * game whose NicoGameInfo::api_version is 4 or more): the name the
     * programs know the game by, its ROM set's as MAME's and Supermodel's
     * ("lostwsga"; NULL: it gives none), and what it shows of its players
     * (NICO_OUTPUTS_*), given through NicoHost::gun_outputs */
    const char* gun_outputs_game;
    uint32_t gun_outputs_have;
    /* 2. 3. 5. 6. Its frames, from version 6 on (read only of a game whose
     * NicoGameInfo::api_version is 6 or more): the board's adapter, compiled
     * into the game's module from the engine it keeps. new_source: a source
     * of its snapshots, a new one each call; new_live_frames: the frames of
     * the game as it runs (NULL: the module cannot run it); extras: nonzero,
     * the renderer's extras are on where a player never said (they were made
     * for this game; from version 13 NICO_EXTRAS_* says which) */
    const NicoSource* (*new_source)(void);
    const NicoLiveFrames* (*new_live_frames)(void);
    int extras;
    /* 10. The lever, from version 7 on (read only of a game whose
     * NicoGameInfo::api_version is 7 or more): what its module needs of
     * the game (NICO_MODULE_LEVER; NULL: a lever of three buttons, its
     * view as wide as its 4:3 screen, the mouse taking the sight where it points) */
    void (*lever_needs)(NicoLeverNeeds* out);
    /* The renderer's own drawings it asks for (NICO_TOUCH_*), from version 8
     * on (read only of a game whose NicoGameInfo::api_version is 8 or more):
     * the engine's Effects page lists the switch of such a drawing for a game
     * that asks for it alone */
    uint32_t touches;
    /* 11. The engine's own settings that start otherwise for this game, from
     * version 15 on (read only of a game whose NicoGameInfo::api_version is
     * 15 or more; NULL or a count of 0: the engine's own first values): the
     * value a setting of the modules' pages (its gun module's, its lever's,
     * a pad's vibration) has until the player changes it, and the one its
     * menu's arrow puts back. What the player set, kept in the settings'
     * file, still wins. An id that is no such setting, or a value it does
     * not take, is left out ({"sight", 0}: a game that draws its own sights
     * starts with the engine's crosshair Off) */
    const NicoSettingStart* setting_starts;
    size_t setting_start_count;
    /* Which way it is played, from version 17 on (read only of a game whose
     * NicoGameInfo::api_version is 17 or more; NULL: it makes no difference
     * to the game): NICO_EXPERIENCE_*. Told by the game's own program before
     * start, and again when the player changes it as the game runs; the
     * engine's editor plays the PC edition (before it did, it told nothing:
     * a game takes the arcade's until told) */
    void (*experience)(int which);
    /* A game played from a menu, from version 20 on (read only of a game
     * whose NicoGameInfo::api_version is 20 or more; NULL: the program's
     * PLAY shows the game as it is, from what its cabinet shows between
     * games). begin_game: PLAY was chosen in the program's main menu, any
     * thread, the game held or not: the game puts in by itself what a
     * cabinet asks for (a coin, START), unseen (shown() is 0 from before
     * this returns), until its player's first choice; one that goes already
     * is just shown. in_game: nonzero while a game goes, from that first
     * choice until its game over has been seen: when it ends, the program's
     * main menu comes back over it, and PLAY begins another */
    void (*begin_game)(void);
    int (*in_game)(void);
    /* The main menu from a game half way, from version 24 on (read only of a
     * game whose NicoGameInfo::api_version is 24 or more; NULL, or 0
     * returned: it cannot, and the program ends and starts again at its main
     * menu). MAIN MENU was chosen in the pause menu, any thread, the game
     * held: it goes back, unseen and unheard (shown() is 0 from before this
     * returns), to what its cabinet shows between games, as if the one that
     * went had never begun. in_game() is 0 once it is there, and
     * begin_game() does not come before that */
    int (*go_home)(void);
    /* Sync to monitor, from version 26 on (read only of a game whose
     * NicoGameInfo::api_version is 26 or more; either NULL: it always goes by
     * its own clock, and the engine does not offer it). by_refresh: the
     * game's frames go by the screen's refreshes, `hz` a second as measured
     * (close to the game's own rate: 57.5 for a Model 3 game), or by its own
     * clock again (0). Said at every picture. refreshed: one came, a frame of
     * the game begins. Without them for a while (a window being dragged) it
     * goes on by its clock. Any thread. On the engine's Model 3 board they
     * are board_by_refresh and board_refreshed */
    void (*by_refresh)(double hz);
    void (*refreshed)(void);
    /* 10. The light guns' recoil under the cabinet's own names, from version
     * 28 on (read only of a game whose NicoGameInfo::api_version is 28 or
     * more, that gives gun_outputs_game): each player's, as Supermodel names
     * the output that drives the gun's motor ("LampView2"; NULL: none), sent
     * as well as P1_CtmRecoil and P2_CtmRecoil and at the same moments. The
     * configurations made for the emulator hear those names alone */
    const char* gun_outputs_recoil[NICO_PLAYERS];
} NicoGame;

/* NicoGame::experience: the PC edition (a main menu; what a cabinet shows
 * between games may be gone past), and the arcade game as it was */
#define NICO_EXPERIENCE_PC 0
#define NICO_EXPERIENCE_ARCADE 1

/* The one name a game's module exports */
typedef const NicoGame* (*NicoGameEntry)(void);
NICO_GAME_EXPORT const NicoGame* nico_game_entry(void);

#ifdef __cplusplus
}
#endif

#endif /* NICO_GAME_API_H */
