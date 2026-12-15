// Per-builder opt-in. Read the launch override once, before a game can
// choose its defaults. Repeating setup must leave explicit choices alone.
#pragma once
#include <cstdlib>
#include <cstring>

namespace model3 {

class BuilderOption {
    enum class State : unsigned char { GameDefault, Off, On };
    State state_ = State::GameDefault;

public:
    explicit BuilderOption(const char* name) {
        const char* value = std::getenv(name);
        if (value && *value) state_ = std::strcmp(value, "1") == 0 ? State::On : State::Off;
    }

    void prefer_enabled() {
        if (state_ == State::GameDefault) state_ = State::On;
    }
    bool enabled() const { return state_ == State::On; }
};

}   // namespace model3
