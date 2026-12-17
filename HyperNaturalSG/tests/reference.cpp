// El proceso Python envía las decisiones del selector y las pistas completas
// de referencia. Comparar antes de aplicar la mezcla y convertir a PCM16.
#include "Sampler.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using namespace HNS;
static Kit kit;
static Sampler engine;

static void read(void *dst, unsigned n) {
    if (fread(dst, 1, n, stdin) != n) std::abort();
}

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    std::vector<Byte> bytes(ftell(f));
    rewind(f);
    if (fread(bytes.data(), 1, bytes.size(), f) != bytes.size()) return 1;
    fclose(f);
    if (auto error = kit.open(bytes.data(), bytes.size())) {
        fprintf(stderr, "%s\n", error);
        return 1;
    }
    engine.reset(kit);
    unsigned hits = 0, tracks = 0, splices = 0;
    unsigned long long frames = 0;
    for (unsigned i = 0; i < kit.count; ++i) {
        const Route &r = kit.routes[i];
        for (;;) {
            Byte velocity;
            read(&velocity, 1);
            if (!velocity) break;
            unsigned layer, slot;
            float factor;
            read(&layer, 4);
            read(&slot, 4);
            read(&factor, 4);
            auto hit = engine.command({HN::Note, r.note, velocity}, true);
            if (!hit.variant || hit.layer != layer || hit.variant->slot != slot ||
                hit.gain != factor) {
                fprintf(stderr, "Selector note=%d v=%d\n", r.note, velocity);
                return 1;
            }
            ++hits;
        }
        for (unsigned k = 0; k < r.count; ++k) {
            const Layer &l = r.layers[k];
            for (unsigned j = 0; j < l.count; ++j) {
                for (auto &t : l.variants[j].tracks) {
                    unsigned length, channels;
                    read(&length, 4);
                    read(&channels, 4);
                    if (length != t.length() || (length && channels != t.attack->channels)) return 1;
                    if (!length) continue;
                    ++tracks;
                    splices += t.tail != nullptr;
                    frames += length;
                    std::vector<float> ref(length*channels);
                    read(ref.data(), ref.size()*sizeof(float));
                    Cursor cursor{};
                    for (unsigned pos = 0; pos < length; pos += Frames) {
                        float out[2*Frames]{};
                        cursor.add(kit.scales, t, pos, 1, false, out);
                        for (unsigned n = 0; n < Frames; ++n) {
                            for (unsigned c = 0; c < 2; ++c) {
                                float x = pos+n < length ? ref[(pos+n)*channels+c%channels] : 0;
                                if (x != out[2*n+c]) {
                                    fprintf(stderr, "PCM note=%u slot=%u frame=%u expected=%g got=%g\n",
                                            r.note, l.variants[j].slot, pos+n, x, out[2*n+c]);
                                    return 1;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (fgetc(stdin) != EOF) return 1;
    printf("OK: %u hits, %u variants, %u tracks, %u splices, %llu frames\n",
           hits, kit.variantCount, tracks, splices, frames);
}
