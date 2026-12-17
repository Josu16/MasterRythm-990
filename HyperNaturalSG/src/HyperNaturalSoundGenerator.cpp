#include "HyperNaturalSoundGenerator.h"
#include <circle/string.h>
#include <circle/timer.h>
#include <fatfs/ff.h>

using namespace HNS;

HyperNaturalSoundGenerator::HyperNaturalSoundGenerator(CSoundBaseDevice &device, CSerialDevice &uart)
: CMultiCoreSupport(CMemorySystem::Get()), sound(device), serial(uart) {}

// Solo desde el bucle principal. Las IRQ nunca esperan por la consola.
void HyperNaturalSoundGenerator::send(const char *text) {
    CString line(text);
    line += '\n';
    unsigned offset = 0;
    while (offset < line.GetLength()) {
        int n = serial.Write(line.c_str()+offset, line.GetLength()-offset);
        if (n < 0) return;
        offset += n;
        if (offset < line.GetLength()) WaitForInterrupt();
    }
}

bool HyperNaturalSoundGenerator::load() {
    FATFS fs;
    FIL file;
    if (f_mount(&fs, "USB:", 1) != FR_OK) {
        f_mount(nullptr, "USB:", 0);
        send("HNSG error mount USB");
        return false;
    }
    if (f_open(&file, "USB:/KIT.HNK", FA_READ) != FR_OK) {
        f_mount(nullptr, "USB:", 0);
        send("HNSG error open USB:/KIT.HNK");
        return false;
    }

    const auto bytes = f_size(&file);
    const auto available = CMemorySystem::Get()->GetHeapFreeSpace(HEAP_LOW);
    constexpr unsigned reserve = 12*1024*1024;
    CString line;
    line.Format("HNSG kit=%u KiB heap=%u KiB", unsigned(bytes/1024), unsigned(available/1024));
    send(line);
    bool ok = bytes >= 2084 && available > reserve && bytes <= available-reserve;
    Byte *data = ok ? static_cast<Byte *>(CMemorySystem::HeapAllocate(bytes, HEAP_LOW)) : nullptr;
    if (!data) {
        send("HNSG error kit size or insufficient heap");
        ok = false;
    }
    unsigned offset = 0;
    while (ok && offset < bytes) {
        UINT n = bytes-offset > 65536 ? 65536 : bytes-offset;
        UINT received = 0;
        if (f_read(&file, data+offset, n, &received) != FR_OK || received != n) {
            ok = false;
            break;
        }
        offset += n;
        if (!(offset % (64*1024*1024))) {
            line.Format("HNSG loaded=%u MiB", offset/(1024*1024));
            send(line);
        }
    }
    if (f_close(&file) != FR_OK) ok = false;
    if (f_mount(nullptr, "USB:", 0) != FR_OK) ok = false;
    if (!ok) {
        if (data) send("HNSG error USB read");
        return false;
    }
    if (auto error = kit.open(data, offset)) {
        send(error);
        return false;
    }
    line.Format("HNSG NXAC=%u variants=%u heap_left=%u KiB",
                kit.sourceCount, kit.variantCount,
                unsigned(CMemorySystem::Get()->GetHeapFreeSpace(HEAP_LOW)/1024));
    send(line);
    return true;
}

bool HyperNaturalSoundGenerator::start() {
    if (!load() || !sound.AllocateQueueFrames(2*Frames) || !Initialize()) return false;
    sound.SetWriteFormat(SoundFormatSigned16, 2);
    if (kit.benchmark) {
        send("HNSG measuring NXAC, 64 frames, 1451 us");
        for (unsigned lanes = 1; lanes <= Lanes; lanes += 2)
            for (auto n : Sizes)
                results[resultCount++] = measure(team, kit, lanes, n, CTimer::GetClockTicks);
    }
    team.sampler.reset(kit);
    for (unsigned i = 0; i < kit.count; ++i) levels[i].set(kit.routes[i].level);
    Audio silence{};
    for (unsigned i = 0; i < 2; ++i)
        if (sound.Write(&silence, sizeof silence) != int(sizeof silence)) return false;
    live.set(1);
    notify();
    while (!ready.full()) HNS::wait();
    sound.RegisterNeedDataCallback(consume, this);
    if (!sound.Start()) return false;
    serial.RegisterCharReceivedHandler(receive, this);
    sendCatalog();
    report();

    unsigned sent = 0, reported = 0;
    for (;;) {
        unsigned request = catalog.get(), details = diagnostics.get();
        if (request != sent || details != reported) {
            sendCatalog();
            sent = request;
            if (details != reported) {
                report();
                reported = details;
            }
        }
        WaitForInterrupt();
    }
}

void HyperNaturalSoundGenerator::Run(unsigned core) {
    if (core == 1) {
        while (!live.get()) HNS::wait();
        produce();
    } else if (core == 2 || core == 3) {
        for (;;) if (!team.step(core-1)) HNS::wait();
    }
}

void HyperNaturalSoundGenerator::receive(u8 byte, int status, void *context) {
    auto &sg = *static_cast<HyperNaturalSoundGenerator *>(context);
    if (status) {
        sg.parser.reset();
        return;
    }
    HN::Command cmd;
    if (!sg.parser.push(byte, cmd)) return;
    if (cmd.type != HN::List && !sg.team.sampler.mapped(cmd.note)) return;
    if (!sg.commands.push(cmd)) sg.drops.set(sg.drops.get()+1);
}

void HyperNaturalSoundGenerator::produce() {
    for (;;) {
        while (ready.full()) HNS::wait();
        unsigned start = CTimer::GetClockTicks();
        HN::Command cmd;
        for (unsigned i = 0; i < 63 && commands.pop(cmd); ++i) {
            if (cmd.type == HN::List) {
                diagnostics.set(diagnostics.get()+1);
                continue;
            }
            auto hit = team.sampler.command(cmd);
            if (hit.variant) triggers.set(triggers.get()+1);
            if (cmd.type == HN::Gain) {
                levels[team.sampler.mapped(cmd.note)-1].set(cmd.value);
                catalog.set(catalog.get()+1);
            }
        }
        Audio output;
        auto load = team.render(output, kit.workers);
        ready.push(output);
        notify();
        unsigned elapsed = CTimer::GetClockTicks()-start;
        blocks.set(blocks.get()+1);
        if (elapsed > worst.get()) worst.set(elapsed);
        if (elapsed > BudgetUs) late.set(late.get()+1);
        if (load.voices > peakVoices.get()) peakVoices.set(load.voices);
        if (load.tracks > peakTracks.get()) peakTracks.set(load.tracks);
        clips.set(clips.get()+load.clips);
        stolen.set(team.sampler.stolen);
    }
}

// La IRQ consume únicamente bloques terminados. Nunca espera a los decodificadores.
void HyperNaturalSoundGenerator::consume(void *context) {
    auto &sg = *static_cast<HyperNaturalSoundGenerator *>(context);
    Audio output{};
    if (!sg.ready.pop(output)) sg.starvation.set(sg.starvation.get()+1);
    notify();
    if (sg.sound.Write(&output, sizeof output) != int(sizeof output))
        sg.shortWrites.set(sg.shortWrites.get()+1);
}

void HyperNaturalSoundGenerator::sendCatalog() {
    send("\n@HN BEGIN");
    unsigned sum = 0;
    CString line;
    for (unsigned i = 0; i < kit.count; ++i) {
        const auto &r = kit.routes[i];
        line.Format("@HN %u %u %s", unsigned(r.note), levels[i].get(), r.name);
        sum = HN::catalogSum(sum, line.c_str());
        send(line.c_str());
    }
    line.Format("@HN END %u %u", kit.count, sum);
    send(line.c_str());
}

void HyperNaturalSoundGenerator::report() {
    CString line;
    line.Format("HNSG cores=%u blocks=%u hits=%u peak_voices=%u peak_tracks=%u",
                kit.workers, blocks.get(), triggers.get(), peakVoices.get(), peakTracks.get());
    send(line.c_str());
    line.Format("HNSG max_us=%u late=%u empty=%u short=%u drops=%u stolen=%u clips=%u",
                worst.get(), late.get(), starvation.get(), shortWrites.get(),
                drops.get(), stolen.get(), clips.get());
    send(line.c_str());
    if (resultCount) send("NXAC cores hits minVoices avgTracks avg_us p99_us max_us late/1024");
    for (unsigned i = 0; i < resultCount; ++i) {
        const auto &r = results[i];
        line.Format("NXAC %u %u %u %u %u %u %u %u", r.lanes, r.voices, r.minVoices,
                    r.meanTracks, r.average, r.p99, r.worst, r.late);
        send(line.c_str());
    }
}
