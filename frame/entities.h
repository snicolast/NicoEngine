// The editor's list of what a frame holds (viewer/editor.h, the Entities
// panel): its models, by the view each is in. Game-free: whatever made the
// frame, a model is an Entity of the scene.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "nico_frame.h"

namespace nico {

// The models of one view, in the frame's order
struct EntityGroup {
    uint32_t view = 0;                // index in Frame::views
    std::vector<uint32_t> models;     // indices in Frame::models
};

// Every view that has a model that answers `filter`, in the frame's order of
// the views. `filter`: part of a model's id as hex digits, any case, with or
// without 0x (a space or nothing: every model)
std::vector<EntityGroup> entity_groups(const Frame& frame, const std::string& filter);

// The filter's digits, lower case, without 0x and spaces; false: something
// else is in it (nothing answers it)
bool entity_filter(const std::string& filter, std::string& digits);

// A model's id as the list shows it: 0x and six hex digits (more if it needs them)
std::string entity_name(const Model& model);

}  // namespace nico
