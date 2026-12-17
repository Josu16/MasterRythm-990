// Ejecuta el mismo núcleo que la Raspberry con hilos del ordenador.
#include "RenderTeam.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
using namespace HNS;
static Kit kit;
static RenderTeam team;

static unsigned micros() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

static void demo(const char *path) {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw "No se puede crear WAV";
    team.sampler.reset(kit);
    // 4 compases a 90 bpm, semicorcheas con swing, 4 s para las colas.
    constexpr unsigned beats = 64;
    constexpr unsigned step = Rate/6;
    constexpr unsigned frames = beats*step+4*Rate;
    constexpr unsigned bytes = (frames/Frames)*sizeof(Audio);
    auto u32 = [&](unsigned v) { out.write(reinterpret_cast<char *>(&v), 4); };
    out.write("RIFF", 4); u32(bytes+36); out.write("WAVEfmt ", 8);
    u32(16); u32(0x00020001); u32(Rate); u32(4*Rate); u32(0x00100004);
    out.write("data", 4); u32(bytes);

    unsigned next = 0, clips = 0, peak = 0, hits = 0, voices = 0, tracks = 0;
    auto hit = [&](Byte note, Byte velocity) {
        if (team.sampler.command({HN::Note, note, velocity}).variant) ++hits;
    };
    for (unsigned pos = 0; pos+Frames <= frames; pos += Frames) {
        if (next < beats && pos+Frames > next*step + (next%2 ? step/8 : 0)) {
            unsigned k = next%16, bar = next/16;
            if (k == 0 || k == 7 || k == 10 || (bar%2 && k == 14)) hit(36, k ? 106 : 120);
            if (k == 4 || k == 12) hit(bar == 2 ? 40 : 38, k == 4 ? 113 : 122);
            if (k == 3 || k == 11 || (bar%2 && k == 9)) hit(38, 40+k);
            if (k == 0 && !(bar%2)) hit(49, 104);
            if (bar == 3 && k >= 13) hit(k == 13 ? 48 : k == 14 ? 45 : 41, 114);
            else if (k%2 == 0) hit(bar == 2 ? 51 : k == 14 ? 46 : 42, k%4 ? 77 : 99);
            else if (k == 15) hit(44, 88);
            ++next;
        }
        Audio output;
        auto load = team.render(output, kit.workers);
        clips += load.clips;
        voices = std::max(voices, load.voices);
        tracks = std::max(tracks, load.tracks);
        for (auto sample : output.pcm) peak = std::max(peak, unsigned(std::abs(sample)));
        out.write(reinterpret_cast<char *>(&output), sizeof output);
    }
    out.close();
    if (!out || !peak) throw "Error de demo o salida silenciosa";
    printf("WAV: %u hits, peak=%u/32767, clips=%u, peak voices=%u tracks=%u\n",
           hits, peak, clips, voices, tracks);
}

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) return 1;
    std::ifstream in(argv[1], std::ios::binary | std::ios::ate);
    if (!in || in.tellg() <= 0 || in.tellg() > 512*1024*1024) return 1;
    std::vector<Byte> file(in.tellg());
    in.seekg(0);
    if (!in.read(reinterpret_cast<char *>(file.data()), file.size())) return 1;
    if (auto error = kit.open(file.data(), file.size())) {
        fprintf(stderr, "%s\n", error);
        return 1;
    }
    printf("Host: %u NXAC, %u variants, %u bytes for kit index and render team\n",
           kit.sourceCount, kit.variantCount, unsigned(sizeof kit+sizeof team));
    Signal stop;
    auto worker = [&](unsigned lane) {
        while (!stop.get()) if (!team.step(lane)) HNS::wait();
    };
    std::thread t1(worker, 1), t2(worker, 2);
    puts("cores hits minVoices avgTracks avg_us p99_us max_us late/1024");
    for (unsigned lanes : {1u, 3u}) {
        for (unsigned n : Sizes) {
            auto r = measure(team, kit, lanes, n, micros);
            printf("%u %u %u %u %u %u %u %u\n", lanes, n, r.minVoices, r.meanTracks,
                   r.average, r.p99, r.worst, r.late);
        }
    }
    int code = 0;
    try {
        if (argc == 3) demo(argv[2]);
    } catch (const char *msg) {
        fprintf(stderr, "%s\n", msg);
        code = 1;
    }
    stop.set(1);
    t1.join();
    t2.join();
    return code;
}
