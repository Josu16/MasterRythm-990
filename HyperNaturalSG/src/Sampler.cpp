#include "Sampler.h"

namespace HNS {
static unsigned rotate(unsigned v) { return (v << 1) | (v >> 31); }

Selection Selector::select(const Route &r, Byte velocity) {
    // Inversa de los umbrales floor(128*k/N), incluso si N no divide a 128.
    unsigned i = ((r.velocity[velocity]+1u)*r.count-1)/128;
    const Layer &layer = r.layers[i];
    unsigned j = 0;
    if (layer.count > 1) {
        state = rotate(state*0x569cf9f3u + 0xf923c1d1u);
        state = rotate(state*0x323785afu + 0xca0d3029u);
        j = (last[i]+1+(state >> 7)%(layer.count-1))%layer.count;
        last[i] = j;
    }
    return {layer.variants+j, i+1, r.gain[velocity]};
}

void Cursor::add(const Scales &scales, const Track &t, unsigned pos,
                 float gain, bool center, float *out) {
    unsigned written = 0;
    while (written < Frames && pos < t.length()) {
        const bool head = pos < t.cut;
        const Nxac *src = head ? t.attack : t.tail;
        unsigned physical = head ? pos : t.at + (pos - t.cut);
        unsigned offset = physical % Frames;
        if (source != src || block != physical/Frames) {
            src->decode(scales, physical, left, right);
            source = src;
            block = physical/Frames;
        }
        unsigned n = (head ? t.cut : t.length()) - pos;
        if (n > Frames-offset) n = Frames-offset;
        if (n > Frames-written) n = Frames-written;
        for (unsigned i = 0; i < n; ++i) {
            float a = left[offset+i], b = right[offset+i];
            if (center) a = b = (a+b)*0.5f;
            out[2*(written+i)] += a*gain;
            out[2*(written+i)+1] += b*gain;
        }
        written += n;
        pos += n;
    }
}

void Voice::render(const Scales &scales, float *mix) {
    float pair[Frames*2]{};
    for (unsigned m = 0; m < Mics; ++m) {
        const Track &track = variant->tracks[m];
        if (frame < track.length())
            cursors[m].add(scales, track, frame, gain*route->mix[m], m == 0 && route->dualClose, pair);
    }
    for (unsigned i = 0; i < Frames; ++i) {
        float ramp = float(Frames-1-i)/(Frames-1);
        for (unsigned c = 0; c < 2; ++c) {
            unsigned j = 2*i+c;
            last[c] = pair[j]*(release ? ramp : 1.0f) + fade[c]*ramp;
            mix[j] += last[c];
        }
    }
    fade[0] = fade[1] = 0;
    frame += Frames;
    if (release || frame >= variant->frames) variant = nullptr;
}

void Sampler::reset(const Kit &bank) {
    kit = &bank;
    next = stolen = 0;
    for (auto &v : voices) v.variant = nullptr;
    for (auto &id : mapping) id = 0;
    for (unsigned i = 0; i < kit->count; ++i) {
        const Route &r = kit->routes[i];
        mapping[r.note] = i+1;
        levels[i] = r.level;
        selectors[i] = {kit->seed, {}};
    }
}

Selection Sampler::command(HN::Command cmd, bool stress) {
    unsigned id = mapped(cmd.note);
    if (!id || !cmd.valid() || cmd.type == HN::List) return {};
    --id;
    if (cmd.type == HN::Gain) {
        levels[id] = cmd.value;
        return {};
    }
    if (!levels[id] && !stress) return {};
    const Route &r = kit->routes[id];
    Selection hit = selectors[id].select(r, cmd.value);
    hit.gain *= (stress ? 127 : levels[id])/127.0f;
    unsigned pick = next;
    bool free = false;
    for (unsigned n = 0; n < MaxVoices; ++n) {
        unsigned i = (next+n)%MaxVoices;
        Voice &v = voices[i];
        if (!v.variant) {
            if (!free) pick = i;
            free = true;
            if (stress || !r.choke) break;
        } else {
            if (!stress && r.choke && r.choke == v.route->choke) v.release = true;
            if (!free && (v.release != voices[pick].release ? v.release : v.frame > voices[pick].frame))
                pick = i;
        }
    }
    next = (pick+1)%MaxVoices;
    Voice &v = voices[pick];
    if (!free) ++stolen;
    for (unsigned c = 0; c < 2; ++c) {
        v.fade[c] = free ? 0 : v.last[c];
        v.last[c] = v.fade[c];
    }
    v.variant = hit.variant;
    v.route = &r;
    v.frame = 0;
    v.gain = hit.gain;
    v.release = false;
    for (auto &cursor : v.cursors) cursor.source = nullptr;
    return hit;
}

void Sampler::renderLane(unsigned lane, unsigned lanes) {
    Mix &m = mix[lane];
    for (auto &s : m.samples) s = 0;
    m.voices = m.tracks = m.remaining = 0;
    for (unsigned i = lane; i < MaxVoices; i += lanes) {
        Voice &v = voices[i];
        if (!v.variant) continue;
        ++m.voices;
        for (auto &t : v.variant->tracks) m.tracks += v.frame < t.length();
        v.render(kit->scales, m.samples);
        m.remaining += v.variant != nullptr;
    }
}

unsigned Sampler::finish(Audio &output, unsigned lanes) const {
    unsigned clips = 0;
    for (unsigned i = 0; i < Frames*2; ++i) {
        float x = mix[0].samples[i];
        for (unsigned j = 1; j < lanes; ++j) x += mix[j].samples[i];
        if (x > 1) { x = 1; ++clips; }
        if (x < -1) { x = -1; ++clips; }
        output.pcm[i] = static_cast<int16_t>(x*32767);
    }
    return clips;
}
}
