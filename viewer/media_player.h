// A video with its sound, or a piece of music, played by Windows (the Media
// Foundation media engine, no other library): the sound goes to the default
// device by itself, a video's pictures come back as pixels for whoever draws
// them. Any format Windows plays (MP4 with H.264 and AAC, MP3, WAV).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace viewer {

class MediaPlayer {
public:
    MediaPlayer() = default;
    ~MediaPlayer() { close(); }
    MediaPlayer(const MediaPlayer&) = delete;
    MediaPlayer& operator=(const MediaPlayer&) = delete;

    // Starts loading it, paused (`loop`: it begins again at its end). false:
    // Windows has no media engine, or the file is not there. A file Windows
    // cannot play shows up as failed()
    bool open(const std::string& path, bool loop = false);
    void close();
    bool is_open() const { return impl_ != nullptr; }

    void play();
    void pause();
    void set_volume(float v);   // 0..1
    bool failed() const;        // Windows gave up on the file
    bool ended() const;         // played to its end (the last picture stays)
    double position() const;    // seconds into it
    bool size(int& w, int& h) const;   // a video's own size, once known

    // The picture now, `w` x `h` pixels of red, green, blue and alpha (opaque).
    // false: there is none newer than the one given last
    bool picture(int w, int h, std::vector<uint8_t>& rgba);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}   // namespace viewer
