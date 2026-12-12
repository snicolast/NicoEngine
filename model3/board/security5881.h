// Sega 315-5881: the security chip of the Step 2.x boards that have one,
// at 0xF01A0000. A game writes encrypted (and often compressed) data into
// the chip's RAM (0xF0180000, a 16-bit word every 4 bytes), then reads the
// clear data back from the data register, one 16-bit word at a time.
//
// Ported from MAME's 315-5881_crypt.cpp (the cipher by Andreas Naive and
// Olivier Galibert, the compression by David Haywood), keeping its tables
// and its stream logic; used under MAME's BSD-3-Clause licence:
//
// Copyright (c) Andreas Naive, Olivier Galibert, David Haywood
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
// 1. Redistributions of source code must retain the above copyright notice,
//    this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
// 3. Neither the name of the copyright holder nor the names of its
//    contributors may be used to endorse or promote products derived from
//    this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// (Header only: board.cpp includes it, so the games that list the kit's
// files by hand need no new file.)
#pragma once

#include <cstdint>
#include <cstring>
#include <utility>

namespace model3 {

struct Security5881Box {
    uint8_t table[64];
    int inputs[6];    // positions of the input bits, -1: no input but the key
    int outputs[2];   // positions of the output bits
};

namespace security5881 {

inline constexpr Security5881Box FN1_SBOXES[4][4] = {
    {   // 1st round
        {
            {
                0,3,2,2,1,3,1,2,3,2,1,2,1,2,3,1,3,2,2,0,2,1,3,0,0,3,2,3,2,1,2,0,
                2,3,1,1,2,2,1,1,1,0,2,3,3,0,2,1,1,1,1,1,3,0,3,2,1,0,1,2,0,3,1,3,
            },
            {3,4,5,7,-1,-1},
            {0,4}
        },

        {
            {
                2,2,2,0,3,3,0,1,2,2,3,2,3,0,2,2,1,1,0,3,3,2,0,2,0,1,0,1,2,3,1,1,
                0,1,3,3,1,3,3,1,2,3,2,0,0,0,2,2,0,3,1,3,0,3,2,2,0,3,0,3,1,1,0,2,
            },
            {0,1,2,5,6,7},
            {1,6}
        },

        {
            {
                0,1,3,0,3,1,1,1,1,2,3,1,3,0,2,3,3,2,0,2,1,1,2,1,1,3,1,0,0,2,0,1,
                1,3,1,0,0,3,2,3,2,0,3,3,0,0,0,0,1,2,3,3,2,0,3,2,1,0,0,0,2,2,3,3,
            },
            {0,2,5,6,7,-1},
            {2,3}
        },

        {
            {
                3,2,1,2,1,2,3,2,0,3,2,2,3,1,3,3,0,2,3,0,3,3,2,1,1,1,2,0,2,2,0,1,
                1,3,3,0,0,3,0,3,0,2,1,3,2,1,0,0,0,1,1,2,0,1,0,0,0,1,3,3,2,0,3,3,
            },
            {1,2,3,4,6,7},
            {5,7}
        },
    },
    {   // 2nd round
        {
            {
                3,3,1,2,0,0,2,2,2,1,2,1,3,1,1,3,3,0,0,3,0,3,3,2,1,1,3,2,3,2,1,3,
                2,3,0,1,3,2,0,1,2,1,3,1,2,2,3,3,3,1,2,2,0,3,1,2,2,1,3,0,3,0,1,3,
            },
            {0,1,3,4,5,7},
            {0,4}
        },

        {
            {
                2,0,1,0,0,3,2,0,3,3,1,2,1,3,0,2,0,2,0,0,0,2,3,1,3,1,1,2,3,0,3,0,
                3,0,2,0,0,2,2,1,0,2,3,3,1,3,1,0,1,3,3,0,0,1,3,1,0,2,0,3,2,1,0,1,
            },
            {0,1,3,4,6,-1},
            {1,5}
        },

        {
            {
                2,2,2,3,1,1,0,1,3,3,1,1,2,2,2,0,0,3,2,3,3,0,2,1,2,2,3,0,1,3,0,0,
                3,2,0,3,2,0,1,0,0,1,2,2,3,3,0,2,2,1,3,1,1,1,1,2,0,3,1,0,0,2,3,2,
            },
            {1,2,5,6,7,6},
            {2,7}
        },

        {
            {
                0,1,3,3,3,1,3,3,1,0,2,0,2,0,0,3,1,2,1,3,1,2,3,2,2,0,1,3,0,3,3,3,
                0,0,0,2,1,1,2,3,2,2,3,1,1,2,0,2,0,2,1,3,1,1,3,3,1,1,3,0,2,3,0,0,
            },
            {2,3,4,5,6,7},
            {3,6}
        },
    },
    {   // 3rd round
        {
            {
                0,0,1,0,1,0,0,3,2,0,0,3,0,1,0,2,0,3,0,0,2,0,3,2,2,1,3,2,2,1,1,2,
                0,0,0,3,0,1,1,0,0,2,1,0,3,1,2,2,2,0,3,1,3,0,1,2,2,1,1,1,0,2,3,1,
            },
            {1,2,3,4,5,7},
            {0,5}
        },

        {
            {
                1,2,1,0,3,1,1,2,0,0,2,3,2,3,1,3,2,0,3,2,2,3,1,1,1,1,0,3,2,0,0,1,
                1,0,0,1,3,1,2,3,0,0,2,3,3,0,1,0,0,2,3,0,1,2,0,1,3,3,3,1,2,0,2,1,
            },
            {0,2,4,5,6,7},
            {1,6}
        },

        {
            {
                0,3,0,2,1,2,0,0,1,1,0,0,3,1,1,0,0,3,0,0,2,3,3,2,3,1,2,0,0,2,3,0,
                // unused?
                255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
            },
            {0,2,4,6,7,-1},
            {2,3}
        },

        {
            {
                0,0,1,0,0,1,0,2,3,3,0,3,3,2,3,0,2,2,2,0,3,2,0,3,1,0,0,3,3,0,0,0,
                2,2,1,0,2,0,3,2,0,0,3,1,3,3,0,0,2,1,1,2,1,0,1,1,0,3,1,2,0,2,0,3,
            },
            {0,1,2,3,6,-1},
            {4,7}
        },
    },
    {   // 4th round
        {
            {
                0,3,3,3,3,3,2,0,0,1,2,0,2,2,2,2,1,1,0,2,2,1,3,2,3,2,0,1,2,3,2,1,
                3,2,2,3,1,0,1,0,0,2,0,1,2,1,2,3,1,2,1,1,2,2,1,0,1,3,2,3,2,0,3,1,
            },
            {0,1,3,4,5,6},
            {0,5}
        },

        {
            {
                0,3,0,0,2,0,3,1,1,1,2,2,2,1,3,1,2,2,1,3,2,2,3,3,0,3,1,0,3,2,0,1,
                3,0,2,0,1,0,2,1,3,3,1,2,2,0,2,3,3,2,3,0,1,1,3,3,0,2,1,3,0,2,2,3,
            },
            {0,1,2,3,5,7},
            {1,7}
        },

        {
            {
                0,1,2,3,3,3,3,1,2,0,2,3,2,1,0,1,2,2,1,2,0,3,2,0,1,1,0,1,3,1,3,1,
                3,1,0,0,1,0,0,0,0,1,2,2,1,1,3,3,1,2,3,3,3,2,3,0,2,2,1,3,3,0,2,0,
            },
            {2,3,4,5,6,7},
            {2,3}
        },

        {
            {
                0,2,1,1,3,2,0,3,1,0,1,0,3,2,1,1,2,2,0,3,1,0,1,2,2,2,3,3,0,0,0,0,
                1,2,1,0,2,1,2,2,2,3,2,3,0,1,3,0,0,1,3,0,0,1,1,0,1,0,0,0,0,2,0,1,
            },
            {0,1,2,4,6,7},
            {4,6}
        },
    },
};

inline constexpr Security5881Box FN2_SBOXES[4][4] = {
    {   // 1st round
        {
            {
                3,3,0,1,0,1,0,0,0,3,0,0,1,3,1,2,0,3,3,3,2,1,0,1,1,1,2,2,2,3,2,2,
                2,1,3,3,1,3,1,1,0,0,1,2,0,2,2,1,1,2,3,1,2,1,3,1,2,2,0,1,3,0,2,2,
            },
            {1,3,4,5,6,7},
            {0,7}
        },

        {
            {
                0,1,3,0,1,1,2,3,2,0,0,3,2,1,3,1,3,3,0,0,1,0,0,3,0,3,3,2,3,2,0,1,
                3,2,3,2,2,1,3,1,1,1,0,3,3,2,2,1,1,2,0,2,0,1,1,0,1,0,1,1,2,0,3,0,
            },
            {0,3,5,6,5,0},
            {1,2}
        },

        {
            {
                0,2,2,1,0,1,2,1,2,0,1,2,3,3,0,1,3,1,1,2,1,2,1,3,3,2,3,3,2,1,0,1,
                0,1,0,2,0,1,1,3,2,0,3,2,1,1,1,3,2,3,0,2,3,0,2,2,1,3,0,1,1,2,2,2,
            },
            {0,2,3,4,7,-1},
            {3,4}
        },

        {
            {
                2,3,1,3,2,0,1,2,0,0,3,3,3,3,3,1,2,0,2,1,2,3,0,2,0,1,0,3,0,2,1,0,
                2,3,0,1,3,0,3,2,3,1,2,0,3,1,1,2,0,3,0,0,2,0,2,1,2,2,3,2,1,2,3,1,
            },
            {1,2,5,6,-1,-1},
            {5,6}
        },
    },
    {   // 2nd round
        {
            {
                2,3,1,3,1,0,3,3,3,2,3,3,2,0,0,3,2,3,0,3,1,1,2,3,1,1,2,2,0,1,0,0,
                2,1,0,1,2,0,1,2,0,3,1,1,2,3,1,2,0,2,0,1,3,0,1,0,2,2,3,0,3,2,3,0,
            },
            {0,1,4,5,6,7},
            {0,7}
        },

        {
            {
                0,2,2,0,2,2,0,3,2,3,2,1,3,2,3,3,1,1,0,0,3,0,2,1,1,3,3,2,3,2,0,1,
                1,2,3,0,1,0,3,0,3,1,0,2,1,2,0,3,2,3,1,2,2,0,3,2,3,0,0,1,2,3,3,3,
            },
            {0,2,3,6,7,-1},
            {1,5}
        },

        {
            {
                1,0,3,0,0,1,2,1,0,0,1,0,0,0,2,3,2,2,0,2,0,1,3,0,2,0,1,3,2,3,0,1,
                1,2,2,2,1,3,0,3,0,1,1,0,3,2,3,3,2,0,0,3,1,2,1,3,3,2,1,0,2,1,2,3,
            },
            {2,3,4,6,7,2},
            {2,3}
        },

        {
            {
                2,3,1,3,1,1,2,3,3,1,1,0,1,0,2,3,2,1,0,0,2,2,0,1,0,2,2,2,0,2,1,0,
                3,1,2,3,1,3,0,2,1,0,1,0,0,1,2,2,3,2,3,1,3,2,1,1,2,0,2,1,3,3,1,0,
            },
            {1,2,3,4,5,6},
            {4,6}
        },
    },
    {   // 3rd round
        {
            {
                0,3,0,1,3,0,0,2,1,0,1,3,2,2,2,0,3,3,3,0,2,2,0,3,0,0,2,3,0,3,2,1,
                3,3,0,3,0,2,3,3,1,1,1,0,2,2,1,1,3,0,3,1,2,0,2,0,0,0,3,2,1,1,0,0,
            },
            {1,4,5,6,7,5},
            {0,5}
        },

        {
            {
                0,3,0,1,3,0,3,1,3,2,2,2,3,0,3,2,2,1,2,2,0,3,2,2,0,0,2,1,1,3,2,3,
                2,3,3,1,2,0,1,2,2,1,0,0,0,0,2,3,1,2,0,3,1,3,1,2,3,2,1,0,3,0,0,2,
            },
            {0,2,3,4,6,7},
            {1,7}
        },

        {
            {
                2,2,0,3,0,3,1,0,1,1,2,3,2,3,1,0,0,0,3,2,2,0,2,3,1,3,2,0,3,3,1,3,
                // unused?
                255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
            },
            {1,2,4,7,2,-1},
            {2,4}
        },

        {
            {
                0,2,3,1,3,1,1,0,0,1,3,0,2,1,3,3,2,0,2,1,1,2,3,3,0,0,0,2,0,2,3,0,
                3,3,3,3,2,3,3,2,3,0,1,0,2,3,3,2,0,1,3,1,0,1,2,3,3,0,2,0,3,0,3,3,
            },
            {0,1,2,3,5,7},
            {3,6}
        },
    },
    {   // 4th round
        {
            {
                0,1,1,0,0,1,0,2,3,3,0,1,2,3,0,2,1,0,3,3,2,0,3,0,0,2,1,0,1,0,1,3,
                0,3,3,1,2,0,3,0,1,3,2,0,3,3,1,3,0,2,3,3,2,1,1,2,2,1,2,1,2,0,1,1,
            },
            {0,1,2,4,7,-1},
            {0,5}
        },

        {
            {
                2,0,0,2,3,0,2,3,3,1,1,1,2,1,1,0,0,2,1,0,0,3,1,0,0,3,3,0,1,0,1,2,
                0,2,0,2,0,1,2,3,2,1,1,0,3,3,3,3,3,3,1,0,3,0,0,2,0,3,2,0,2,2,0,1,
            },
            {0,1,3,5,6,-1},
            {1,3}
        },

        {
            {
                0,1,1,2,1,3,1,1,0,0,3,1,1,1,2,0,3,2,0,1,1,2,3,3,3,0,3,0,0,2,0,3,
                3,2,0,0,3,2,3,1,2,3,0,3,2,0,1,2,2,2,0,2,0,1,2,2,3,1,2,2,1,1,1,1,
            },
            {0,2,3,4,5,7},
            {2,7}
        },

        {
            {
                0,1,2,0,3,3,0,3,2,1,3,3,0,3,1,1,3,2,3,2,3,0,0,0,3,0,2,2,3,2,2,3,
                2,2,3,1,2,3,1,2,0,3,0,2,3,1,0,0,3,2,1,2,1,2,1,3,1,0,2,3,3,1,3,2,
            },
            {2,3,4,5,6,7},
            {4,6}
        },
    },
};

inline constexpr int FN1GK = 38, FN2GK = 32;
inline constexpr int FN1_GAME_KEY_SCHEDULING[FN1GK][2] = {
    {1,29},  {1,71},  {2,4},   {2,54},  {3,8},   {4,56},  {4,73},  {5,11},
    {6,51},  {7,92},  {8,89},  {9,9},   {9,39},  {9,58},  {10,90}, {11,6},
    {12,64}, {13,49}, {14,44}, {15,40}, {16,69}, {17,15}, {18,23}, {18,43},
    {19,82}, {20,81}, {21,32}, {22,5},  {23,66}, {24,13}, {24,45}, {25,12},
    {25,35}, {26,61}, {27,10}, {27,59}, {28,25}, {29,86}
};
inline constexpr int FN2_GAME_KEY_SCHEDULING[FN2GK][2] = {
    {0,0},   {1,3},   {2,11},  {3,20},  {4,22},  {5,23},  {6,29},  {7,38},
    {8,39},  {9,55},  {9,86},  {9,87},  {10,50}, {11,57}, {12,59}, {13,61},
    {14,63}, {15,67}, {16,72}, {17,83}, {18,88}, {19,94}, {20,35}, {21,17},
    {22,6},  {23,85}, {24,16}, {25,25}, {26,92}, {27,47}, {28,28}, {29,90}
};
inline constexpr int FN1_SEQUENCE_KEY_SCHEDULING[20][2] = {
    {0,52},  {1,34},  {2,17},  {3,36}, {4,84},  {4,88},  {5,57},  {6,48},
    {6,68},  {7,76},  {8,83},  {9,30}, {10,22}, {10,41}, {11,38}, {12,55},
    {13,74}, {14,19}, {14,80}, {15,26}
};
inline constexpr int FN2_SEQUENCE_KEY_SCHEDULING[16] = {77,34,8,42,36,27,69,66,13,9,79,31,49,7,24,64};
inline constexpr int FN2_MIDDLE_RESULT_SCHEDULING[16] = {1,10,44,68,74,78,81,95,2,4,30,40,41,51,53,58};

inline constexpr uint8_t TREES[9][2][32] = {
    {
        {0x01,0x10,0x0f,0x05,0xc4,0x13,0x87,0x0a,0xcc,0x81,0xce,0x0c,0x86,0x0e,0x84,0xc2,
            0x11,0xc1,0xc3,0xcf,0x15,0xc8,0xcd,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0xc7,0x02,0x03,0x04,0x80,0x06,0x07,0x08,0x09,0xc9,0x0b,0x0d,0x82,0x83,0x85,0xc0,
            0x12,0xc6,0xc5,0x14,0x16,0xca,0xcb,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
    {
        {0x02,0x80,0x05,0x04,0x81,0x10,0x15,0x82,0x09,0x83,0x0b,0x0c,0x0d,0xdc,0x0f,0xde,
            0x1c,0xcf,0xc5,0xdd,0x86,0x16,0x87,0x18,0x19,0x1a,0xda,0xca,0xc9,0x1e,0xce,0xff,},
        {0x01,0x17,0x03,0x0a,0x08,0x06,0x07,0xc2,0xd9,0xc4,0xd8,0xc8,0x0e,0x84,0xcb,0x85,
            0x11,0x12,0x13,0x14,0xcd,0x1b,0xdb,0xc7,0xc0,0xc1,0x1d,0xdf,0xc3,0xc6,0xcc,0xff,},
    },
    {
        {0xc6,0x80,0x03,0x0b,0x05,0x07,0x82,0x08,0x15,0xdc,0xdd,0x0c,0xd9,0xc2,0x14,0x10,
            0x85,0x86,0x18,0x16,0xc5,0xc4,0xc8,0xc9,0xc0,0xcc,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0x01,0x02,0x12,0x04,0x81,0x06,0x83,0xc3,0x09,0x0a,0x84,0x11,0x0d,0x0e,0x0f,0x19,
            0xca,0xc1,0x13,0xd8,0xda,0xdb,0x17,0xde,0xcd,0xcb,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
    {
        {0x01,0x80,0x0d,0x04,0x05,0x15,0x83,0x08,0xd9,0x10,0x0b,0x0c,0x84,0x0e,0xc0,0x14,
            0x12,0xcb,0x13,0xca,0xc8,0xc2,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0xc5,0x02,0x03,0x07,0x81,0x06,0x82,0xcc,0x09,0x0a,0xc9,0x11,0xc4,0x0f,0x85,0xd8,
            0xda,0xdb,0xc3,0xdc,0xdd,0xc1,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
    {
        {0x01,0x80,0x06,0x0c,0x05,0x81,0xd8,0x84,0x09,0xdc,0x0b,0x0f,0x0d,0x0e,0x10,0xdb,
            0x11,0xca,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0xc4,0x02,0x03,0x04,0xcb,0x0a,0x07,0x08,0xd9,0x82,0xc8,0x83,0xc0,0xc1,0xda,0xc2,
            0xc9,0xc3,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
    {
        {0x01,0x02,0x06,0x0a,0x83,0x0b,0x07,0x08,0x09,0x82,0xd8,0x0c,0xd9,0xda,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0xc3,0x80,0x03,0x04,0x05,0x81,0xca,0xc8,0xdb,0xc9,0xc0,0xc1,0x0d,0xc2,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
    {
        {0x01,0x02,0x03,0x04,0x81,0x07,0x08,0xd8,0xda,0xd9,0xff,0xff,0xff,0xff,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0xc2,0x80,0x05,0xc9,0xc8,0x06,0x82,0xc0,0x09,0xc1,0xff,0xff,0xff,0xff,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
    {
        {0x01,0x80,0x04,0xc8,0xc0,0xd9,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0xc1,0x02,0x03,0x81,0x05,0xd8,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
    {
        {0x01,0xd8,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
        {0xc0,0x80,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
            0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,},
    },
};

inline int bit(uint32_t v, int n) { return int((v >> n) & 1); }

// bitswap<16>(v, b15, ..., b0): bit 15 of the result is bit b15 of v, ...
inline int bitswap16(int v, const int (&order)[16]) {
    int r = 0;
    for (int i = 0; i < 16; i++) r |= bit(uint32_t(v), order[i]) << (15 - i);
    return r;
}

inline int feistel(int input, const Security5881Box* boxes, uint32_t subkeys) {
    int result = 0;
    for (int m = 0; m < 4; ++m) {   // 4 sboxes
        int aux = 0;
        for (int k = 0; k < 6; ++k)
            if (boxes[m].inputs[k] != -1) aux |= bit(uint32_t(input), boxes[m].inputs[k]) << k;
        aux = boxes[m].table[(aux ^ subkeys) & 0x3f];
        for (int k = 0; k < 2; ++k) result |= bit(uint32_t(aux), k) << boxes[m].outputs[k];
        subkeys >>= 6;
    }
    return result;
}

}  // namespace security5881

class Security5881 {
public:
    // The chip's RAM as it reads it: 16-bit word `index` (big-endian)
    using ReadWord = uint16_t (*)(uint32_t index);

    // A board's chip with the game's key (its security part's number)
    void reset(uint32_t game_key, ReadWord read) {
        *this = Security5881();
        key_ = game_key;
        read_ = read;
        // The game key's part of the subkeys: the same for every word
        for (int j = 0; j < security5881::FN1GK; ++j)
            if (security5881::bit(key_, security5881::FN1_GAME_KEY_SCHEDULING[j][0]))
                fn1_game_[security5881::FN1_GAME_KEY_SCHEDULING[j][1] / 24] ^=
                    1u << (security5881::FN1_GAME_KEY_SCHEDULING[j][1] % 24);
        for (int j = 0; j < security5881::FN2GK; ++j)
            if (security5881::bit(key_, security5881::FN2_GAME_KEY_SCHEDULING[j][0]))
                fn2_game_[security5881::FN2_GAME_KEY_SCHEDULING[j][1] / 24] ^=
                    1u << (security5881::FN2_GAME_KEY_SCHEDULING[j][1] % 24);
    }

    // The registers (a 64-bit big-endian bus: 0x10 address low, 0x12 address
    // high, 0x18 subkey, 0x1C data; 0x00 status, never busy)
    void address_low(uint16_t data) {
        cur_address_ = (cur_address_ & 0xffff0000u) | data;
        enc_ready_ = false;
        first_read_ = true;
    }
    void address_high(uint16_t /*data*/) {   // (as MAME: always 0, the games' RAM is at 0)
        cur_address_ &= 0x0000ffffu;
        enc_ready_ = false;
        buffer_bit_ = 7;
        buffer_bit2_ = 15;
        first_read_ = true;
    }
    void subkey(uint16_t data_be) { subkey_ = uint16_t((data_be >> 8) | (data_be << 8)); enc_ready_ = false; }
    uint16_t data() {
        if (first_read_) {   // a dummy word before the stream
            first_read_ = false;
            return 0;
        }
        return next_word();
    }

private:
    enum { BUFFER_SIZE = 2, LINE_SIZE = 512, FLAG_COMPRESSED = 0x20000 };

    uint32_t key_ = 0;
    ReadWord read_ = nullptr;
    uint32_t fn1_game_[4] = {}, fn2_game_[4] = {};
    bool first_read_ = false;
    uint8_t buffer_[BUFFER_SIZE] = {};
    uint8_t lines_[2][LINE_SIZE] = {};
    int line_ = 0;   // lines_[line_] is the line being read, the other the one before
    uint32_t cur_address_ = 0;
    uint16_t subkey_ = 0, dec_hist_ = 0;
    uint32_t dec_header_ = 0;
    bool enc_ready_ = false;
    int buffer_pos_ = 0, line_buffer_pos_ = 0, line_buffer_size_ = 0, buffer_bit_ = 0, buffer_bit2_ = 0;
    uint8_t buffer2_[2] = {};
    uint16_t buffer2a_ = 0;
    int block_size_ = 0, block_pos_ = 0, block_numlines_ = 0, done_compression_ = 0;

    uint16_t next_word() {
        if (!enc_ready_) enc_start();
        const uint8_t* base;
        if (dec_header_ & FLAG_COMPRESSED) {
            if (line_buffer_pos_ == line_buffer_size_) {   // no data left to read
                if (done_compression_ == 1) enc_start();
                line_fill();
            }
            base = lines_[line_] + line_buffer_pos_;
            line_buffer_pos_ += 2;
        } else {
            if (buffer_pos_ == BUFFER_SIZE) enc_fill();
            base = buffer_ + buffer_pos_;
            buffer_pos_ += 2;
        }
        return uint16_t((base[0] << 8) | base[1]);
    }

    uint16_t block_decrypt(uint16_t sequence_key, uint16_t counter, uint16_t data) const {
        using namespace security5881;
        uint32_t fn1_subkeys[4], fn2_subkeys[4];
        memcpy(fn1_subkeys, fn1_game_, sizeof fn1_subkeys);
        memcpy(fn2_subkeys, fn2_game_, sizeof fn2_subkeys);
        for (int j = 0; j < 20; ++j)
            if (bit(sequence_key, FN1_SEQUENCE_KEY_SCHEDULING[j][0]))
                fn1_subkeys[FN1_SEQUENCE_KEY_SCHEDULING[j][1] / 24] ^= 1u << (FN1_SEQUENCE_KEY_SCHEDULING[j][1] % 24);
        for (int j = 0; j < 16; ++j)
            if (bit(sequence_key, j))
                fn2_subkeys[FN2_SEQUENCE_KEY_SCHEDULING[j] / 24] ^= 1u << (FN2_SEQUENCE_KEY_SCHEDULING[j] % 24);

        // First Feistel network
        static constexpr int COUNTER_ORDER[16] = {5, 12, 14, 13, 9, 3, 6, 4, 8, 1, 15, 11, 0, 7, 10, 2};
        int aux = bitswap16(counter, COUNTER_ORDER);
        int B = aux >> 8;
        int A = (aux & 0xff) ^ feistel(B, FN1_SBOXES[0], fn1_subkeys[0]);
        B ^= feistel(A, FN1_SBOXES[1], fn1_subkeys[1]);
        A ^= feistel(B, FN1_SBOXES[2], fn1_subkeys[2]);
        B ^= feistel(A, FN1_SBOXES[3], fn1_subkeys[3]);
        int middle_result = (B << 8) | A;
        for (int j = 0; j < 16; ++j)
            if (bit(uint32_t(middle_result), j))
                fn2_subkeys[FN2_MIDDLE_RESULT_SCHEDULING[j] / 24] ^= 1u << (FN2_MIDDLE_RESULT_SCHEDULING[j] % 24);

        // Second Feistel network
        static constexpr int DATA_ORDER[16] = {14, 3, 8, 12, 13, 7, 15, 4, 6, 2, 9, 5, 11, 0, 1, 10};
        aux = bitswap16(data, DATA_ORDER);
        B = aux >> 8;
        A = (aux & 0xff) ^ feistel(B, FN2_SBOXES[0], fn2_subkeys[0]);
        B ^= feistel(A, FN2_SBOXES[1], fn2_subkeys[1]);
        A ^= feistel(B, FN2_SBOXES[2], fn2_subkeys[2]);
        B ^= feistel(A, FN2_SBOXES[3], fn2_subkeys[3]);
        static constexpr int RESULT_ORDER[16] = {15, 7, 6, 14, 13, 12, 5, 4, 3, 2, 11, 10, 9, 1, 0, 8};
        return uint16_t(bitswap16((B << 8) | A, RESULT_ORDER));
    }

    uint16_t get_decrypted_16() {
        uint16_t enc = read_ ? read_(cur_address_) : 0;
        uint16_t dec = block_decrypt(subkey_, uint16_t(cur_address_), enc);
        uint16_t res = uint16_t((dec & 3) | (dec_hist_ & 0xfffc));
        dec_hist_ = dec;
        cur_address_++;
        return res;
    }

    void enc_start() {
        block_pos_ = 0;
        done_compression_ = 0;
        buffer_pos_ = BUFFER_SIZE;
        if (buffer_bit2_ < 14) {   // bits left in the decompression buffer: they start the header
            dec_header_ = uint32_t(buffer2a_ & 0x0003) << 16;
        } else {
            dec_hist_ = 0;
            dec_header_ = uint32_t(get_decrypted_16()) << 16;
        }
        dec_header_ |= get_decrypted_16();
        // (lines) * (line length); compressed streams are sent line by line
        block_numlines_ = int(dec_header_ & 0x000000ff) + 1;
        int blocky = int((dec_header_ & 0x0001ff00) >> 8) + 1;
        block_size_ = block_numlines_ * blocky;
        if (dec_header_ & FLAG_COMPRESSED) {
            line_buffer_size_ = blocky;
            line_buffer_pos_ = line_buffer_size_;
            buffer_bit_ = 7;
            buffer_bit2_ = 15;
        }
        enc_ready_ = true;
    }

    void enc_fill() {
        for (int i = 0; i != BUFFER_SIZE; i += 2) {
            uint16_t val = get_decrypted_16();
            buffer_[i] = uint8_t(val);
            buffer_[i + 1] = uint8_t(val >> 8);
            block_pos_ += 2;
            if (!(dec_header_ & FLAG_COMPRESSED) && block_pos_ == block_size_) enc_start();   // the next header
        }
        buffer_pos_ = 0;
    }

    int get_compressed_bit() {
        if (buffer_bit2_ == 15) {
            buffer_bit2_ = 0;
            buffer2a_ = get_decrypted_16();
            buffer2_[0] = uint8_t(buffer2a_);
            buffer2_[1] = uint8_t(buffer2a_ >> 8);
            buffer_pos_ = 0;
        } else {
            buffer_bit2_++;
        }
        int res = (buffer2_[(buffer_pos_ & 1) ^ 1] >> buffer_bit_) & 1;
        buffer_bit_--;
        if (buffer_bit_ == -1) {
            buffer_bit_ = 7;
            buffer_pos_++;
        }
        return res;
    }

    void line_fill() {
        using namespace security5881;
        line_ ^= 1;   // the line just read becomes the previous one
        uint8_t* lc = lines_[line_];
        const uint8_t* lp = lines_[line_ ^ 1];
        line_buffer_pos_ = 0;
        for (int i = 0; i != line_buffer_size_;) {
            // vlc 0: start of line; 1: interior; 2-9: 7-1 bytes from the end
            int slot = i ? i < line_buffer_size_ - 7 ? 1 : (i & 7) + 1 : 0;
            uint32_t tmp = 0;
            while (!(tmp & 0x80)) tmp = TREES[slot][get_compressed_bit()][tmp];
            if (tmp == 0xff) continue;   // (an empty node: as MAME, nothing is written)
            int count = int(tmp & 7) + 1;
            if (tmp & 0x40) {   // copy from the previous line
                static constexpr int OFFSETS[4] = {0, 1, 0, -1};
                int offset = OFFSETS[(tmp & 0x18) >> 3];
                for (int j = 0; j != count; j++) {
                    lc[i ^ 1] = lp[((i + offset) % line_buffer_size_) ^ 1];
                    i++;
                }
            } else {   // a byte from the stream, written `count` times
                int byte = 0;
                for (int k = 0; k < 8; k++) byte = (byte << 1) | get_compressed_bit();
                for (int j = 0; j != count; j++) lc[(i++) ^ 1] = uint8_t(byte);
            }
        }
        block_pos_++;
        if (block_numlines_ == block_pos_) done_compression_ = 1;
    }
};

}  // namespace model3
