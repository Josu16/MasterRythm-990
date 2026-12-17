#include "RenderTeam.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using namespace HNS;

static void store(Byte *p, unsigned v) {
    for (unsigned i = 0; i < 4; ++i) p[i] = v >> (8*i);
}

static void crc(std::vector<Byte> &b) {
    unsigned c = ~0u;
    for (unsigned i = 12; i < b.size(); ++i) {
        c ^= b[i];
        for (int j = 0; j < 8; ++j) c = (c>>1) ^ ((c&1) ? 0xedb88320 : 0);
    }
    store(b.data()+4, b.size());
    store(b.data()+8, ~c);
}

// NXAC B2 mono, modo directo de 4 bits. Segundo bloque mudo y parcial.
static std::vector<Byte> fixture() {
    std::vector<Byte> b(2084);
    auto put = [&](unsigned v) {
        auto n = b.size();
        b.resize(n+4);
        store(b.data()+n, v);
    };
    memcpy(b.data(), "HNK1", 4);
    store(b.data()+12, Rate);
    store(b.data()+16, 1);
    store(b.data()+20, 1);
    store(b.data()+24, 3);
    for (unsigned i = 0; i < 256; ++i) store(b.data()+1060+4*i, 0x3f800000);
    put(1152);
    auto big = [&](unsigned v) { put(__builtin_bswap32(v)); };
    big(0x3a5920b2); big(1); big(2061); big(2048); big(64); big(0x472c4400); big(1120); big(32);
    for (unsigned i = 0; i < 32; ++i) {
        b.insert(b.end(), 2, 0);
        b.insert(b.end(), 32, 0x98);
    }
    big(0x472c4400); big(0); big(0); put(1);
    big(0x472c4400); big(0); big(1088); put(0);
    auto pos = b.size();
    b.resize(pos+708);
    b[pos] = 36; b[pos+1] = 127; b[pos+3] = 1; b[pos+4] = 'A';
    store(b.data()+pos+56, 0x3f800000);
    for (unsigned i = 1; i < 128; ++i) {
        b[pos+68+i] = i;
        store(b.data()+pos+196+4*i, 0x3f800000);
    }
    put(1); put(77); put(1); put(29); put(1); put(95);
    b.resize(b.size()+32);
    crc(b);
    return b;
}

static Kit kit;
static RenderTeam team;
static Sampler serial;
static void testModes() {
    Scales scales{};
    scales.step[0] = 1;
    // B3 con audio antes del índice. Componente M silencioso, S activa.
    // Códigos cero dan una sucesión exacta para cada orden de integración.
    for (unsigned mode = 1; mode <= 9; ++mode) {
        unsigned bits = 4+2*((mode-1)%3);
        unsigned size = 32*(2+8*bits);
        std::vector<Byte> b(296+size+16);
        memcpy(b.data(), "NXAC v1.1", 9);
        auto p = b.data()+256;
        store(p, 0x3a5920b3); store(p+4, 2); store(p+8, 2048);
        store(p+12, 2048); store(p+16, 64); store(p+20, 0x472c4400);
        store(p+24, 296+size); store(p+28, 16); store(p+32, 296); store(p+36, size);
        auto row = b.data()+296+size;
        store(row, 0x472c4400);
        row[13] = mode;
        Nxac source;
        assert(source.open(b.data(), b.size()));
        float left[Frames], right[Frames];
        source.decode(scales, 2047, left, right);
        float step = -0.5f*((1<<bits)-1)/(1<<bits);
        for (unsigned i = 1; i <= Frames; ++i) {
            float x = step*(mode <= 3 ? 1 : mode <= 6 ? i : (i*(i+1)/2));
            assert(left[i-1] == x && right[i-1] == -x);
        }
        row[13] = 10;
        assert(!source.open(b.data(), b.size()));
    }
}

static void testKit() {
    auto b = fixture();
    assert(!kit.open(b.data(), b.size()));
    auto &track = kit.variants[0].tracks[0];
    assert(track.length() == 1995);
    Cursor cursor{};
    float data[128]{};
    cursor.add(kit.scales, track, 0, 1, false, data);
    assert(data[0] == 1.5f/16 && data[1] == data[0] && data[2] == .5f/16);
    cursor.add(kit.scales, track, 1980, 1, false, data);
    assert(data[0] == 3.f/16 && data[4] == 1.5f/16);
    for (unsigned size : {0u, 32u, 2083u, unsigned(b.size()-1)}) assert(kit.open(b.data(), size));
    for (unsigned offset : {20u, 2084u, 2088u, 2088u+1120+12, 3240u+3, 3240u+708,
                            3240u+716, 3240u+720, 3240u+728}) {
        auto bad = b;
        store(bad.data()+offset, 0xffffffff);
        crc(bad);
        assert(kit.open(bad.data(), bad.size()));
    }
    b[100] ^= 1;
    assert(kit.open(b.data(), b.size()));
}

static void testSelector() {
    Route r{};
    r.count = 12;
    r.velocity[93] = 93;
    r.gain[93] = .5f;
    r.layers[8] = {kit.variants, 4};
    Selector selector{};
    const Variant *last = kit.variants;
    for (unsigned n = 0; n < 1000; ++n) {
        auto hit = selector.select(r, 93);
        assert(hit.layer == 9 && hit.gain == .5f && hit.variant != last);
        last = hit.variant;
    }
}

static void testThreads() {
    auto b = fixture();
    assert(!kit.open(b.data(), b.size()));
    auto &s = team.sampler;
    s.reset(kit);
    Audio out;
    assert(!s.command({HN::Note, 35, 127}).variant);
    assert(!s.command({HN::Note, 36, 0}).variant);
    s.command({HN::Note, 36, 127});
    s.command({HN::Gain, 36, 0});
    assert(!s.command({HN::Note, 36, 127}).variant);
    assert(team.render(out, 1).voices == 1 && out.pcm[0] != 0);
    kit.routes[0].choke = 1;
    s.command({HN::Gain, 36, 127});
    s.command({HN::Note, 36, 127});
    assert(team.render(out, 1).voices == 2);
    assert(team.render(out, 1).voices == 1);
    kit.routes[0].choke = 0;
    s.reset(kit);
    serial.reset(kit);
    Signal stop;
    auto worker = [&](unsigned lane) {
        while (!stop.get()) if (!team.step(lane)) HNS::wait();
    };
    std::thread t1(worker, 1), t2(worker, 2);
    for (unsigned block = 0; block < 1000; ++block) {
        for (unsigned i = 0; i < (block%70 == 0 ? 65u : 1u); ++i) {
            HN::Command cmd{HN::Note, 36, 100};
            serial.command(cmd);
            s.command(cmd);
        }
        Audio expected;
        serial.renderLane(0, 1);
        serial.finish(expected, 1);
        auto load = team.render(out, 3);
        assert(load.voices == serial.mix[0].voices && load.voices <= MaxVoices);
        assert(!memcmp(&expected, &out, sizeof out));
    }
    assert(s.stolen && s.stolen == serial.stolen);
    stop.set(1);
    t1.join();
    t2.join();

    Queue<unsigned, 3> q;
    unsigned x;
    assert(q.push(42) && q.push(43) && !q.push(44));
    assert(q.pop(x) && x == 42 && q.pop(x) && x == 43 && !q.pop(x));
    std::thread producer([&] { for (unsigned i = 0; i < 20000; ++i) while (!q.push(i)) HNS::wait(); });
    for (unsigned i = 0; i < 20000; ++i) {
        while (!q.pop(x)) HNS::wait();
        assert(x == i);
    }
    producer.join();
}

int main() {
    testModes();
    testKit();
    testSelector();
    testThreads();
    puts("OK: HNK1, NXAC B2/B3 (modes 0-9), selector, splice, gain, choke, polyphony, 3 lanes and FIFO");
}
