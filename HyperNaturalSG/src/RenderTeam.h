#pragma once
#include "Sampler.h"
#ifndef __circle__
#include <thread>
#endif

namespace HNS {
// WFE conserva el evento si el productor publica entre la prueba y la espera.
// DSB hace visible el store antes de SEV, incluso en un núcleo dormido.
inline void notify() {
#ifdef __circle__
    asm volatile("dsb ishst; sev" ::: "memory");
#endif
}
inline void wait() {
#ifdef __circle__
    asm volatile("wfe" ::: "memory");
#else
    std::this_thread::yield();
#endif
}

class Signal {
    unsigned value = 0;
public:
    unsigned get() const { return __atomic_load_n(&value, __ATOMIC_ACQUIRE); }
    void set(unsigned n) { __atomic_store_n(&value, n, __ATOMIC_RELEASE); }
};

// Una cola por sentido. Cada índice tiene un único escritor.
template<class T, unsigned Size>
class Queue {
    T slots[Size];
    Signal head, tail;
public:
    bool full() const { return (head.get()+1)%Size == tail.get(); }
    bool empty() const { return head.get() == tail.get(); }
    bool push(const T &v) {
        unsigned pos = head.get();
        unsigned next = (pos+1)%Size;
        if (next == tail.get()) return false;
        slots[pos%Size] = v;
        head.set(next);
        return true;
    }
    bool pop(T &v) {
        unsigned pos = tail.get();
        if (pos == head.get()) return false;
        v = slots[pos%Size];
        tail.set((pos+1)%Size);
        return true;
    }
};

struct Load {
    unsigned voices, tracks, clips, remaining;
};

class RenderTeam {
    Signal epoch, done[Lanes];
public:
    Sampler sampler;

    // Los núcleos auxiliares procesan un subconjunto disjunto de voces.
    bool step(unsigned lane) {
        unsigned job = epoch.get();
        if (job == done[lane].get()) return false;
        sampler.renderLane(lane, Lanes);
        done[lane].set(job);
        notify();
        return true;
    }

    // El coordinador nunca se ejecuta en la IRQ del dispositivo de sonido.
    Load render(Audio &output, unsigned lanes) {
        unsigned job = epoch.get()+1;
        if (lanes == Lanes) {
            epoch.set(job);
            notify();
        }
        sampler.renderLane(0, lanes);
        for (unsigned i = 1; i < lanes; ++i)
            while (done[i].get() != job) wait();
        Load load{0, 0, sampler.finish(output, lanes), 0};
        for (unsigned i = 0; i < lanes; ++i) {
            load.voices += sampler.mix[i].voices;
            load.tracks += sampler.mix[i].tracks;
            load.remaining += sampler.mix[i].remaining;
        }
        return load;
    }
};

constexpr unsigned BudgetUs = Frames*1000000u/Rate;
constexpr unsigned Sizes[] = {1, 4, 8, 12, 16, 24, 32, 48, 64};
struct Result {
    unsigned lanes, voices, minVoices, meanTracks, average, p99, worst, late;
};

// Ensayo sin DAC. El primer ataque es simultáneo. Después se reponen las
// voces que terminan para incluir colas y empalmes en la medición.
constexpr unsigned BenchBlocks = 1024;
template<class Clock>
Result measure(RenderTeam &team, const Kit &kit, unsigned lanes, unsigned voices, Clock clock) {
    team.sampler.reset(kit);
    constexpr unsigned blocks = BenchBlocks;
    unsigned times[blocks], total = 0, late = 0, minimum = voices, tracks = 0;
    unsigned active = 0, sequence = 0;
    Audio audio;
    for (unsigned b = 0; b < blocks; ++b) {
        unsigned start = clock();
        for (unsigned v = active; v < voices; ++v, ++sequence) {
            const Route &r = kit.routes[sequence%kit.count];
            team.sampler.command({HN::Note, r.note, Byte(70+(sequence*17)%58)}, true);
        }
        Load load = team.render(audio, lanes);
        unsigned elapsed = clock()-start;
        active = load.remaining;
        times[b] = elapsed;
        total += elapsed;
        late += elapsed > BudgetUs;
        if (load.voices < minimum) minimum = load.voices;
        tracks += load.tracks;
    }
    for (unsigned i = 1; i < blocks; ++i) {
        unsigned v = times[i], j = i;
        while (j && times[j-1] > v) { times[j] = times[j-1]; --j; }
        times[j] = v;
    }
    return {lanes, voices, minimum, (tracks+blocks/2)/blocks, total/blocks,
            times[(blocks*99-1)/100], times[blocks-1], late};
}
}
