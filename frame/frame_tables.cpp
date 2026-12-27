// The game API's tables of frames (frame_tables.h)
#include "frame_tables.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>

namespace nico {

namespace {

// A text into a caller's buffer of `size` bytes, cut to fit, always ended
void put(const std::string& text, char* out, size_t size) {
    if (!out || !size) return;
    const size_t n = text.size() < size - 1 ? text.size() : size - 1;
    memcpy(out, text.data(), n);
    out[n] = 0;
}

// ---- The game's side ------------------------------------------------------

// A Source as a table: the table, what it is made of, and what its views point into
struct SourceTable {
    NicoSource table{};
    std::unique_ptr<Source> source;
    FrameViewer viewer;
    Frame frame;
    std::vector<Image> images;
    std::vector<NicoImage> image_views;
};
SourceTable* source_of(void* self) { return static_cast<SourceTable*>(self); }

struct LiveFramesTable {
    NicoLiveFrames table{};
    std::unique_ptr<LiveFrames> frames;
    FrameViewer viewer;
    Frame frame;
    std::vector<Image> images;
    std::vector<NicoImage> image_views;
    std::vector<WorldObject> objects;
    std::vector<NicoWorldObject> object_views;
    std::string report, times;
};
LiveFramesTable* live_of(void* self) { return static_cast<LiveFramesTable*>(self); }

size_t give_images(std::vector<Image> images, std::vector<Image>& kept, std::vector<NicoImage>& views, const NicoImage** out) {
    kept = std::move(images);
    view_images(kept, views);
    if (out) *out = views.empty() ? nullptr : views.data();
    return views.size();
}

}   // namespace

const NicoSource* source_table(std::unique_ptr<Source> source) {
    if (!source) return nullptr;
    SourceTable* s = new SourceTable;
    s->source = std::move(source);
    NicoSource& t = s->table;
    t.self = s;
    t.close = [](void* self) { delete source_of(self); };
    t.load_data = [](void* self, const char* dir, char* note, size_t note_size) -> int {
        std::string text;
        const bool ok = source_of(self)->source->load_data(dir ? dir : "", text);
        put(text, note, note_size);
        return ok ? 1 : 0;
    };
    t.set_texture_pack = [](void* self, const char* dir, uint32_t slots) -> int {
        return source_of(self)->source->set_texture_pack(dir ? dir : "", slots) ? 1 : 0;
    };
    t.open = [](void* self, const char* path, char* error, size_t error_size) -> int {
        std::string text;
        const bool ok = source_of(self)->source->open(path ? path : "", text);
        put(text, error, error_size);
        return ok ? 1 : 0;
    };
    t.wide = [](void* self, float by) { source_of(self)->source->wide(by); };
    t.skies = [](void* self, int on) { source_of(self)->source->skies(on != 0); };
    t.lighting = [](void* self, int sun, int shadows) { source_of(self)->source->lighting({sun != 0, shadows != 0}); };
    t.look = [](void* self, NicoLook* out) {
        if (out) *out = view_look(source_of(self)->source->look());
    };
    t.whole = [](void* self, int on, int discarded) { source_of(self)->source->whole(on != 0, discarded != 0); };
    t.frame = [](void* self, int pack_textures, int pack_screen, NicoFrameView* out) {
        SourceTable* s = source_of(self);
        s->source->frame({pack_textures != 0, pack_screen != 0}, s->frame);
        if (out) s->viewer.view(s->frame, *out);
    };
    t.take_images = [](void* self, const NicoImage** out) -> size_t {
        SourceTable* s = source_of(self);
        return give_images(s->source->take_images(), s->images, s->image_views, out);
    };
    return &s->table;
}

const NicoLiveFrames* live_frames_table(std::unique_ptr<LiveFrames> frames) {
    if (!frames) return nullptr;
    LiveFramesTable* s = new LiveFramesTable;
    s->frames = std::move(frames);
    NicoLiveFrames& t = s->table;
    t.self = s;
    t.close = [](void* self) { delete live_of(self); };
    t.set_texture_pack = [](void* self, const char* dir, uint32_t slots) -> int {
        return live_of(self)->frames->set_texture_pack(dir ? dir : "", slots) ? 1 : 0;
    };
    t.started = [](void* self) { live_of(self)->frames->started(); };
    t.stop = [](void* self) { live_of(self)->frames->stop(); };
    t.wide = [](void* self, float by) { live_of(self)->frames->wide(by); };
    t.lighting = [](void* self, int sun, int shadows) { live_of(self)->frames->lighting({sun != 0, shadows != 0}); };
    t.whole = [](void* self, int on, int discarded) { live_of(self)->frames->whole(on != 0, discarded != 0); };
    t.ahead = [](void* self, int on) { live_of(self)->frames->ahead(on != 0, on == NICO_AHEAD_SMOOTH); };
    t.pause = [](void* self, int on) { live_of(self)->frames->pause(on != 0); };
    t.again = [](void* self) { live_of(self)->frames->again(); };
    t.skies = [](void* self) -> int { return live_of(self)->frames->skies() ? 1 : 0; };
    t.objects = [](void* self, const NicoWorldObject** out) -> size_t {
        LiveFramesTable* s = live_of(self);
        s->objects = s->frames->objects();
        view_objects(s->objects, s->object_views);
        if (out) *out = s->object_views.empty() ? nullptr : s->object_views.data();
        return s->object_views.size();
    };
    t.report = [](void* self) -> const char* {
        LiveFramesTable* s = live_of(self);
        s->report = s->frames->report();
        return s->report.c_str();
    };
    t.times = [](void* self) -> const char* {
        LiveFramesTable* s = live_of(self);
        s->times = s->frames->times();
        return s->times.c_str();
    };
    t.frame = [](void* self, int pack_textures, int pack_screen, NicoFrameView* out) -> int {
        LiveFramesTable* s = live_of(self);
        if (!s->frames->frame({pack_textures != 0, pack_screen != 0}, s->frame)) return 0;
        if (out) s->viewer.view(s->frame, *out);
        return 1;
    };
    t.take_images = [](void* self, const NicoImage** out) -> size_t {
        LiveFramesTable* s = live_of(self);
        return give_images(s->frames->take_images(), s->images, s->image_views, out);
    };
    return &s->table;
}

// ---- The engine's side ----------------------------------------------------

namespace {

class TableSource final : public Source {
public:
    explicit TableSource(const NicoSource* table) : t_(table) {}
    ~TableSource() override {
        if (t_->close) t_->close(t_->self);
    }

    bool load_data(const std::string& dir, std::string& note) override {
        char text[2048] = "";
        const bool ok = t_->load_data && t_->load_data(t_->self, dir.c_str(), text, sizeof(text)) != 0;
        note = text;
        return ok;
    }
    bool set_texture_pack(const std::string& dir, uint32_t slots) override {
        return t_->set_texture_pack && t_->set_texture_pack(t_->self, dir.c_str(), slots) != 0;
    }
    bool open(const std::string& path, std::string& error) override {
        char text[2048] = "";
        const bool ok = t_->open && t_->open(t_->self, path.c_str(), text, sizeof(text)) != 0;
        if (!ok) error = text[0] ? text : "the game's adapter could not open it";
        return ok;
    }
    void wide(float by) override {
        if (t_->wide) t_->wide(t_->self, by);
    }
    void skies(bool on) override {
        if (t_->skies) t_->skies(t_->self, on);
    }
    void lighting(Lighting lit) override {
        if (t_->lighting) t_->lighting(t_->self, lit.sun, lit.shadows);
    }
    Look look() const override {
        if (!t_->look) return {};
        NicoLook look = view_look(Look{});   // (what a game that leaves a member alone has: the engine's own)
        t_->look(t_->self, &look);
        return read_look(look);
    }
    void whole(bool on, bool discarded) override {
        if (t_->whole) t_->whole(t_->self, on, discarded);
    }
    void frame(PackUse pack, Frame& out) override {
        NicoFrameView view{};
        if (t_->frame) t_->frame(t_->self, pack.textures, pack.screen, &view);
        reader_.read(view, out);
    }
    std::vector<Image> take_images() override {
        const NicoImage* images = nullptr;
        const size_t count = t_->take_images ? t_->take_images(t_->self, &images) : 0;
        return read_images(images, count);
    }

private:
    const NicoSource* t_;
    FrameReader reader_;
};

}   // namespace

std::unique_ptr<Source> table_source(const NicoSource* table) {
    if (!table) return nullptr;
    return std::make_unique<TableSource>(table);
}

TableFrames::TableFrames(const NicoLiveFrames* table) : table_(table) {}

TableFrames::~TableFrames() {
    if (table_ && table_->close) table_->close(table_->self);
}

bool TableFrames::set_texture_pack(const std::string& dir, uint32_t slots) {
    return table_->set_texture_pack && table_->set_texture_pack(table_->self, dir.c_str(), slots) != 0;
}
void TableFrames::started() {
    if (table_->started) table_->started(table_->self);
}
void TableFrames::stop() {
    if (table_->stop) table_->stop(table_->self);
}
void TableFrames::wide(float by) {
    if (table_->wide) table_->wide(table_->self, by);
}
void TableFrames::lighting(Lighting lit) {
    if (table_->lighting) table_->lighting(table_->self, lit.sun, lit.shadows);
}
void TableFrames::whole(bool on, bool discarded) {
    if (table_->whole) table_->whole(table_->self, on, discarded);
}
void TableFrames::ahead(bool on, bool smooth) {
    if (table_->ahead) table_->ahead(table_->self, on && smooth ? NICO_AHEAD_SMOOTH : int(on));
}

bool TableFrames::changing(const std::function<bool()>& change) {
    if (table_->pause) table_->pause(table_->self, 1);
    const bool taken = change();
    if (taken && table_->again) table_->again(table_->self);
    if (table_->pause) table_->pause(table_->self, 0);
    return taken;
}

bool TableFrames::skies() const { return table_->skies && table_->skies(table_->self) != 0; }

std::vector<WorldObject> TableFrames::objects() const {
    const NicoWorldObject* objects = nullptr;
    const size_t count = table_->objects ? table_->objects(table_->self, &objects) : 0;
    return read_objects(objects, count);
}

std::string TableFrames::report() const {
    const char* text = table_->report ? table_->report(table_->self) : nullptr;
    return text ? text : "";
}

std::string TableFrames::times() const {
    const char* text = table_->times ? table_->times(table_->self) : nullptr;
    char read[80];
    snprintf(read, sizeof(read), "read into the engine's frame %.2f", read_ms_);
    return text && text[0] ? std::string(text) + "; " + read : std::string(read);
}

bool TableFrames::frame(PackUse pack, Frame& out) {
    NicoFrameView view{};
    if (!table_->frame || !table_->frame(table_->self, pack.textures, pack.screen, &view)) return false;
    const auto from = std::chrono::steady_clock::now();
    reader_.read(view, out);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    read_ms_ = read_ms_ == 0 ? ms : read_ms_ * 0.9 + ms * 0.1;
    return true;
}

std::vector<Image> TableFrames::take_images() {
    const NicoImage* images = nullptr;
    const size_t count = table_->take_images ? table_->take_images(table_->self, &images) : 0;
    return read_images(images, count);
}

}   // namespace nico
