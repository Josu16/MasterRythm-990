#pragma once
#include "Nxac.h"
#include "HNProtocol.h"

namespace HNS {
constexpr unsigned MaxLayers = 32, MaxSources = 8192, MaxVariants = 4096;
constexpr unsigned Mics = 3;

struct Track {
    const Nxac *attack, *tail;
    unsigned cut, at;
    unsigned length() const { return cut + (tail ? tail->frames-at : 0); }
};

struct Variant {
    unsigned slot, frames;
    Track tracks[Mics]; // CL, OH, RM
};

struct Layer {
    const Variant *variants;
    unsigned count;
};

struct Route {
    Byte note, level, choke, count;
    const char *name;
    bool dualClose;
    float mix[Mics];
    Byte velocity[128];
    float gain[128];
    Layer layers[MaxLayers];
};

struct Kit {
    Scales scales;
    Nxac sources[MaxSources];
    Variant variants[MaxVariants];
    Route routes[HN::MaxInstruments];
    unsigned count, sourceCount, variantCount, workers, seed;
    bool benchmark;
    // El búfer validado debe permanecer inmutable mientras se usa el kit.
    // Devuelve nullptr si se acepta el archivo completo.
    const char *open(const Byte *data, unsigned size);
};
}
