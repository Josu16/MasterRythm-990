#pragma once
#include "Kit.h"

namespace HNS {
constexpr unsigned MaxVoices = 64, Lanes = 3;
struct Audio {
    int16_t pcm[Frames*2];
};
struct Selection {
    const Variant *variant;
    unsigned layer;
    float gain;
};
struct Selector {
    unsigned state;
    Byte last[MaxLayers];
    Selection select(const Route &route, Byte velocity);
};

// Una caché por perspectiva evita volver a integrar el mismo subbloque
// cuando la cola empieza en una posición no múltiplo de 64.
struct Cursor {
    const Nxac *source;
    unsigned block;
    float left[Frames], right[Frames];
    void add(const Scales &scales, const Track &track, unsigned position,
             float gain, bool center, float *stereo);
};

struct Voice {
    const Variant *variant;
    const Route *route;
    unsigned frame;
    float gain;
    bool release;
    Cursor cursors[Mics];
    float last[2], fade[2];
    void render(const Scales &scales, float *mix);
};

struct Mix {
    float samples[Frames*2];
    unsigned voices, tracks, remaining;
};

class Sampler {
    const Kit *kit;
    Selector selectors[HN::MaxInstruments];
    Byte mapping[128], levels[HN::MaxInstruments];
    Voice voices[MaxVoices];
    unsigned next;
public:
    unsigned stolen;
    Mix mix[Lanes];
    void reset(const Kit &bank);
    Byte level(unsigned index) const { return levels[index]; }
    // Cero si no tiene asignación, índice + 1 en caso contrario.
    unsigned mapped(Byte note) const { return note < 128 ? mapping[note] : 0; }
    Selection command(HN::Command command, bool stress = false);
    // Un escritor por carril. Solo el coordinador modifica las voces entre bloques.
    void renderLane(unsigned lane, unsigned lanes);
    unsigned finish(Audio &output, unsigned lanes) const;
};
}
