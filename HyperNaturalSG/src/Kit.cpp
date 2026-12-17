#include "Kit.h"

namespace HNS {
static unsigned crc32(const Byte *p, unsigned bytes) {
    unsigned table[256];
    for (unsigned i = 0; i < 256; ++i) {
        unsigned x = i;
        for (unsigned bit = 0; bit < 8; ++bit)
            x = (x >> 1) ^ ((x & 1) ? 0xedb88320u : 0);
        table[i] = x;
    }
    unsigned crc = ~0u;
    while (bytes--) crc = table[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

struct Reader {
    const Byte *data;
    unsigned remaining;
    const Byte *take(unsigned bytes) {
        if (bytes > remaining) return nullptr;
        const Byte *p = data;
        data += bytes;
        remaining -= bytes;
        return p;
    }
};

static float real(const Byte *p) {
    float value;
    __builtin_memcpy(&value, p, 4);
    return value;
}

const char *Kit::open(const Byte *data, unsigned size) {
    if (size < 36+2048 || word(data) != 0x314b4e48 || word(data+4) != size ||
        word(data+12) != Rate) return "HNK1 header";
    if (crc32(data+12, size-12) != word(data+8)) return "HNK1 CRC32";
    count = word(data+16);
    sourceCount = word(data+20);
    workers = word(data+24);
    benchmark = word(data+28) != 0;
    seed = word(data+32);
    if (!count || count > HN::MaxInstruments || !sourceCount || sourceCount > MaxSources ||
        (workers != 1 && workers != 3) || word(data+28) > 1) return "HNK1 limits";
    for (unsigned i = 0; i < 256; ++i) {
        float a = real(data+36+4*i), s = real(data+36+1024+4*i);
        if (!(a >= -1 && a <= 1 && s > 0 && s <= 8)) return "NXAC scales";
        scales.anchor[i] = a;
        scales.step[i] = s;
    }
    Reader input{data+36+2048, size-36-2048};
    for (unsigned i = 0; i < sourceCount; ++i) {
        auto len = input.take(4);
        if (!len) return "NXAC size";
        auto src = input.take(word(len));
        if (!src || !sources[i].open(src, word(len))) return "NXAC invalid";
    }

    bool used[128]{};
    variantCount = 0;
    for (unsigned i = 0; i < count; ++i) {
        auto p = input.take(708);
        if (!p || p[0] > 127 || used[p[0]] || p[1] > 127 ||
            !p[3] || p[3] > MaxLayers || !p[4] || p[53] || p[54] > 1) return "HNK1 route";
        Route &r = routes[i];
        r.note = p[0];
        used[r.note] = true;
        r.level = p[1];
        r.choke = p[2];
        r.count = p[3];
        r.name = reinterpret_cast<const char *>(p+4);
        for (unsigned j = 4; p[j]; ++j) if (p[j] < 32) return "HNK1 name";
        r.dualClose = p[54];
        for (unsigned j = 0; j < Mics; ++j) {
            r.mix[j] = real(p+56+j*4);
            if (!(r.mix[j] >= 0 && r.mix[j] <= 2)) return "HNK1 mix";
        }
        for (unsigned j = 0; j < 128; ++j) {
            r.velocity[j] = p[68+j];
            r.gain[j] = real(p+196+4*j);
            if (r.velocity[j] > 127 || (j && !r.velocity[j]) ||
                !(r.gain[j] >= 0 && r.gain[j] <= 1024)) return "HNK1 dynamics";
        }
        for (unsigned k = 0; k < r.count; ++k) {
            auto n = input.take(4);
            if (!n || !word(n) || word(n) > 16 || word(n) > MaxVariants-variantCount)
                return "HNK1 layer";
            Layer &layer = r.layers[k];
            layer = {variants+variantCount, word(n)};
            for (unsigned j = 0; j < layer.count; ++j) {
                auto v = input.take(52);
                if (!v) return "HNK1 variant";
                Variant &variant = variants[variantCount++];
                variant.slot = word(v);
                variant.frames = 0;
                for (unsigned m = 0; m < Mics; ++m) {
                    auto t = v+4+m*16;
                    unsigned a = word(t), cut = word(t+4), b = word(t+8), at = word(t+12);
                    if (a > sourceCount || b > sourceCount || (!a && (cut || b)) ||
                        (!b && at)) return "HNK1 source id";
                    Track &track = variant.tracks[m];
                    track = {a ? &sources[a-1] : nullptr, b ? &sources[b-1] : nullptr, cut, at};
                    if ((a && cut > track.attack->frames) ||
                        (b && (at >= track.tail->frames ||
                               track.attack->channels != track.tail->channels))) return "HNK1 splice";
                    if (track.length() > variant.frames) variant.frames = track.length();
                }
                if (!variant.frames) return "HNK1 empty";
            }
        }
    }
    return input.remaining ? "HNK1 trailing data" : nullptr;
}
}
