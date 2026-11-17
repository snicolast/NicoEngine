// Where frames come from: a game, through its adapter. Today a source reads
// the snapshots a game saves (F9: out/snap/snap_<frame>.bin) and makes the
// frame that was on screen; the same door is the one a running game will
// come through.
//
// Whoever uses a source (the viewer) knows no game: the adapters are compiled
// into the program and found in a list (the viewer's is made by
// CMakeLists.txt).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nico_frame.h"

namespace nico {

class Source {
public:
    virtual ~Source() = default;
    // The game's own files the frames are made with, from its data folder
    // (Model 3: vrom.bin, the models kept in ROM). false: something is
    // missing, told in `note`; frames are made all the same, without it
    virtual bool load_data(const std::string& dir, std::string& note) = 0;
    // The folder of a texture pack to take replacement pictures from, for a
    // renderer that keeps `slots` of them at most. false: no pack there
    virtual bool set_texture_pack(const std::string& dir, uint32_t slots) = 0;
    // A snapshot file. false with the reason in `error`, and the one that was open stays
    virtual bool open(const std::string& path, std::string& error) = 0;
    // The frame of the open snapshot; with_pack: its materials name the
    // pack's pictures (Material::replacement), handed over by take_images
    virtual void frame(bool with_pack, Frame& out) = 0;
    // The pack's pictures the frames made since the last call need
    virtual std::vector<Image> take_images() = 0;
};

// A game the engine has an adapter for
struct Game {
    const char* name;   // "Sega Rally 2"
    const char* id;     // "sr2": in file names and options
    const char* repo;   // its folder's name, where nothing says otherwise
    const char* exe;    // the game's own program: what tells its folder from another game's
    std::unique_ptr<Source> (*source)();
};

}   // namespace nico
