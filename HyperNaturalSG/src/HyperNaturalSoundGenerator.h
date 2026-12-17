#pragma once
#include "RenderTeam.h"
#include <circle/multicore.h>
#include <circle/sound/soundbasedevice.h>
#include <circle/serial.h>

// Capa de hardware. Núcleo 0: USB al arrancar, UART y DMA. Núcleo 1:
// secuencia de comandos y mezcla. Núcleos 2 y 3: carriles opcionales.
class HyperNaturalSoundGenerator : public CMultiCoreSupport {
public:
    HyperNaturalSoundGenerator(CSoundBaseDevice &sound, CSerialDevice &serial);
    bool start();
    void Run(unsigned core) override;

private:
    CSoundBaseDevice &sound;
    CSerialDevice &serial;
    HNS::Kit kit;
    HNS::RenderTeam team;
    HN::Parser parser;
    HNS::Queue<HN::Command, 64> commands;
    HNS::Queue<HNS::Audio, 3> ready;

    HNS::Signal live, catalog, diagnostics, levels[HN::MaxInstruments];
    HNS::Signal drops, starvation, shortWrites;
    HNS::Signal blocks, worst, late, peakVoices, peakTracks, stolen, clips, triggers;
    HNS::Result results[2*(sizeof HNS::Sizes / sizeof(unsigned))];
    unsigned resultCount = 0;

    bool load();
    void produce();
    static void receive(u8 byte, int status, void *context);
    static void consume(void *context);
    void send(const char *text);
    void sendCatalog();
    void report();
};
