// The waves of the sea drawn anew (water.h), in one place for the two that
// work them out: the mesh here (C++), and the light on it, pixel by pixel
// (render/shaders/water.glsl). Nothing but macros, so both can read it.
#ifndef NICO_WATER_WAVES_H
#define NICO_WATER_WAVES_H

// All of it comes round after so many seconds: a wave goes by a whole number
// of times in them
#define WATER_LOOP 60.0
// How far the middle of the waves is over the flat sea it stands for, in metres
#define WATER_OVER 0.7
// A wave is no ruler: its crest bends by this much of its length and back
// every so many of them along it, and it comes in groups, higher and lower,
// so many of its lengths long and wide, which go half as fast as it does
#define WATER_BEND 0.17
#define WATER_BEND_LONG 4.3
#define WATER_GROUP 0.45
#define WATER_GROUP_LONG 7.0
#define WATER_GROUP_WIDE 6.1
// Each wave: the way it runs (along the world's x and z, unit length), its
// length and its height in metres, and how often it goes by in WATER_LOOP (as
// fast as a wave of that length runs in deep water). Its crests are sharper
// than its troughs: height * (2 exp(sin(phase) - 1) - WATER_MEAN)
#define WATER_MEAN 0.9315
#define WATER_WAVES(WAVE)                     \
    WAVE(-0.8192, 0.5736, 38.0, 0.170, 12.0)  \
    WAVE(-0.5150, 0.8572, 26.0, 0.140, 15.0)  \
    WAVE(-0.9703, 0.2419, 17.0, 0.115, 18.0)  \
    WAVE(-0.2419, 0.9703, 11.5, 0.090, 22.0)  \
    WAVE(-0.9816, -0.1908, 7.6, 0.065, 27.0)  \
    WAVE(-0.6820, 0.7314, 5.1, 0.040, 33.0)

#endif
