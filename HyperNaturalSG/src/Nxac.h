#pragma once
#include <stdint.h>

namespace HNS {
using Byte = uint8_t;
constexpr unsigned Frames = 64;
constexpr unsigned Rate = 44100;

// El kit conserva los NXAC completos. La vista nunca es dueña de la memoria.
struct Scales {
    float anchor[256], step[256];
};

struct Nxac {
    const Byte *table, *data;
    unsigned frames, channels;
    bool little;

    bool open(const Byte *src, unsigned bytes);
    // Requiere frame < frames. Devuelve el subbloque que contiene frame,
    // con sus 64 valores por canal, también en el último bloque parcial.
    void decode(const Scales &scales, unsigned frame, float *left, float *right) const;
};

inline unsigned word(const Byte *p) {
    return unsigned(p[0]) | unsigned(p[1]) << 8 | unsigned(p[2]) << 16 | unsigned(p[3]) << 24;
}
}
