#pragma once

#include "HNProtocol.h"

struct Instrument {
    HN::Byte nota;
    HN::Byte gain;
    char nombre[HN::NameSize];
};

class SGSettings {
public:
    enum Result { Incomplete, Complete, Invalid };

    Result readInfoInstruments(char byte);
    Result readUsb(char byte, HN::Command &command);
    int count() const { return total; }
    const Instrument *instrument(int index) const {
        return index >= 0 && index < total ? &instruments[index] : nullptr;
    }

private:
    // Un catálogo incompleto no reemplaza al último catálogo válido.
    Instrument instruments[HN::MaxInstruments]{};
    Instrument staging[HN::MaxInstruments]{};
    int total = 0;
    int received = 0;
    unsigned sum = 0;
    bool receiving = false;

    struct Line {
        char data[HN::NameSize + 16];
        unsigned length = 0;
        bool overflow = false;
        Result push(char byte);
    };
    Line uart, usb;
};
