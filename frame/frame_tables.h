// The game API's tables of frames (api/nico_game_api.h, version 6), and the
// engine's classes on either side of them. On the game's side, its board's
// adapter is a nico::Source for the snapshots and a nico::LiveFrames for the
// game running, made into the tables the API has for them (source_table,
// live_frames_table). On the engine's side, the tables are a nico::Source
// again (table_source) and the frame calls of a nico::Live (TableFrames),
// and every frame is read into one of the engine's own (frame_view.h).
//
// So the engine reads a game's frames the same way whether the game is
// compiled into it or a module it loaded: only the tables cross. Compiled
// with no game: the game's module has it from the engine it keeps.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "frame_view.h"
#include "nico_frame.h"
#include "nico_game_api.h"
#include "source.h"

namespace nico {

// The frames of a game running, as its board's adapter makes them: the
// calls of nico::Live (source.h) that are about its frames, told there.
// The game itself (its start, its controls, its settings) is the engine's
// host's, through the game's table: this is told when the game has started
// and before it stops
class LiveFrames {
public:
    virtual ~LiveFrames() = default;
    virtual bool set_texture_pack(const std::string& dir, uint32_t slots) = 0;
    virtual void started() = 0;
    virtual void stop() = 0;
    virtual void wide(float by) = 0;
    virtual void lighting(Lighting lit) = 0;
    virtual void whole(bool on, bool discarded) = 0;
    virtual void ahead(bool on, bool smooth) = 0;
    // on: once no frame is being made, and none is until off (a setting of
    // the game changes in between); again: the frame in hand made again
    // though nothing it is made from changed
    virtual void pause(bool on) = 0;
    virtual void again() = 0;
    virtual bool skies() const = 0;
    virtual std::vector<WorldObject> objects() const = 0;
    virtual std::string report() const = 0;
    virtual std::string times() const = 0;
    virtual bool frame(PackUse pack, Frame& out) = 0;
    virtual std::vector<Image> take_images() = 0;
};

// The game's side: its adapter as the API's tables (a table's close lets go
// of the table and of what it was made of)
const NicoSource* source_table(std::unique_ptr<Source> source);
const NicoLiveFrames* live_frames_table(std::unique_ptr<LiveFrames> frames);

// The engine's side: a table of snapshots as a Source, closed when the
// Source goes (nullptr: no table)
std::unique_ptr<Source> table_source(const NicoSource* table);

// The engine's side of a running game's frames: the calls nico::Live has for
// them, through the table, which is closed when this goes
class TableFrames {
public:
    explicit TableFrames(const NicoLiveFrames* table);
    ~TableFrames();
    TableFrames(const TableFrames&) = delete;
    TableFrames& operator=(const TableFrames&) = delete;

    bool set_texture_pack(const std::string& dir, uint32_t slots);
    void started();
    void stop();
    void wide(float by);
    void lighting(Lighting lit);
    void whole(bool on, bool discarded);
    void ahead(bool on, bool smooth = false);
    // `change` (a setting of the game's) made while no frame is: true, it
    // was taken, and the frame in hand is made again with it
    bool changing(const std::function<bool()>& change);
    bool skies() const;
    std::vector<WorldObject> objects() const;
    std::string report() const;
    // The adapter's, and how long reading a frame into the engine's takes
    std::string times() const;
    bool frame(PackUse pack, Frame& out);
    std::vector<Image> take_images();

private:
    const NicoLiveFrames* table_;
    FrameReader reader_;
    double read_ms_ = 0;   // (eased over the last frames, as the adapter's times)
};

}   // namespace nico
