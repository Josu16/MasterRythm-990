#include "SGSettings.h"
#include <cassert>
#include <cstdio>
#include <string>

static void checkFrame(HN::Parser &parser, HN::Command cmd) {
    HN::Frame frame(cmd);
    HN::Command decoded{};
    for (unsigned i = 0; i < 4; ++i) {
        assert(parser.push(frame.bytes[i], decoded) == (i == 3));
    }
    assert(decoded.type == cmd.type && decoded.note == cmd.note && decoded.value == cmd.value);
}

static void testProtocol() {
    HN::Parser parser;
    for (HN::Byte note = 0; note < 128; ++note) {
        for (HN::Byte value = 0; value < 128; ++value) {
            if (value) checkFrame(parser, {HN::Note, note, value});
            checkFrame(parser, {HN::Gain, note, value});
        }
    }
    checkFrame(parser, {HN::List, 0, 0});

    HN::Command cmd{};
    const HN::Byte bad[] = {
        36, 100, 0,                      // ruido
        0xF0, 36, 100, 0x79,             // suma incorrecta (0x78)
        0xF0, 36, 0, 0x14,               // Note Off
        0xF2, 1, 0, 0x73,                // consulta inválida
        0xF0, 36, 0xFE, 100, 0x78,       // cabecera desconocida
        0xF1, 36, 20                     // trama truncada
    };
    for (auto b : bad) assert(!parser.push(b, cmd));
    checkFrame(parser, {HN::Note, 36, 100});
    parser.push(0xF0, cmd);
    parser.push(36, cmd);
    parser.reset(); // Error UART.
    assert(!parser.push(100, cmd) && !parser.push(0x78, cmd));
    checkFrame(parser, {HN::Gain, 36, 64});
}

static void testConsole() {
    SGSettings settings;
    HN::Command cmd{};
    auto usb = [&](std::string text) {
        for (char c : text) assert(settings.readUsb(c, cmd) == SGSettings::Incomplete);
        return settings.readUsb('\n', cmd);
    };
    assert(usb("list") == SGSettings::Complete && cmd.type == HN::List);
    assert(usb("note 36 100") == SGSettings::Complete && cmd.type == HN::Note);
    assert(cmd.note == 36 && cmd.value == 100 && cmd.checksum() == 0x78);
    assert(usb("gain 36 0") == SGSettings::Complete && cmd.type == HN::Gain && cmd.value == 0);
    for (auto s : {"note 36 0", "gain 128 0", "gain -1 12", "note 0 128", "gain 1 20x", "list 0"})
        assert(usb(s) == SGSettings::Invalid);
    assert(usb(std::string(200, 'a')) == SGSettings::Invalid);
    assert(usb("note 0 127") == SGSettings::Complete);

    auto uart = [&](std::string text) {
        SGSettings::Result last = SGSettings::Incomplete;
        for (char c : text) {
            auto result = settings.readInfoInstruments(c);
            if (result != SGSettings::Incomplete) last = result;
        }
        return last;
    };
    std::string a = "@HN 36 127 Bombo 1", b = "@HN 42 0 Hi-hat";
    unsigned sum = HN::catalogSum(HN::catalogSum(0, a.c_str()), b.c_str());
    assert(uart("Circle\n\r@HN BEGIN\n\r" + a + "\n\rlog\n" + b + "\r\n") == SGSettings::Incomplete);
    assert(settings.count() == 0);
    assert(uart("@HN END 2 " + std::to_string(sum) + "\n\r") == SGSettings::Complete);
    assert(settings.count() == 2 && settings.instrument(1)->gain == 0);
    assert(!settings.instrument(2) && !settings.instrument(-1));
    assert(uart("@HN BEGIN\n" + a + "\n@HN END 1 0\n") == SGSettings::Invalid);
    assert(uart("@HN BEGIN\n" + b + "\n" + b + "\n") == SGSettings::Invalid);
    assert(uart("@HN BEGIN\n@HN 36 2 " + std::string(50, 'x') + "\n") == SGSettings::Invalid);
    assert(uart("@HN BEGIN\n@HN END 1 0\n") == SGSettings::Invalid);
    assert(settings.count() == 2 && std::string(settings.instrument(0)->nombre) == "Bombo 1");
    assert(uart("@HN BEGIN\n@HN END 0 0\n") == SGSettings::Complete && settings.count() == 0);
}

int main() {
    testProtocol();
    testConsole();
    puts("OK: 32641 tramas, errores UART, consola USB y catalogo.");
}
