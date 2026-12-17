#include "SGSettings.h"
#include <string.h>

// Lee sólo decimales sin signo. El llamador valida el separador.
static bool number(const char *&p, unsigned limit, unsigned &value) {
    if (*p < '0' || *p > '9') return false;
    value = 0;
    do {
        value = value * 10 + (*p++ - '0');
        if (value > limit) return false;
    } while (*p >= '0' && *p <= '9');
    return true;
}

SGSettings::Result SGSettings::Line::push(char byte) {
    if (byte != '\r' && byte != '\n') {
        if (!byte || length >= sizeof(data) - 1) overflow = true;
        else data[length++] = byte;
        return Incomplete;
    }
    data[length] = '\0';
    Result result = overflow ? Invalid : (length ? Complete : Incomplete);
    length = 0;
    overflow = false;
    return result;
}

SGSettings::Result SGSettings::readUsb(char byte, HN::Command &cmd) {
    Result result = usb.push(byte);
    if (result != Complete) return result;
    const char *p = usb.data;
    if (strcmp(p, "list") == 0) {
        cmd = {HN::List, 0, 0};
        return Complete;
    }

    HN::Type type;
    if (strncmp(p, "gain ", 5) == 0) type = HN::Gain;
    else if (strncmp(p, "note ", 5) == 0) type = HN::Note;
    else return Invalid;
    p += 5;
    unsigned note, value;
    if (!number(p, 127, note) || *p++ != ' ' || !number(p, 127, value) || *p) return Invalid;
    cmd = {type, static_cast<HN::Byte>(note), static_cast<HN::Byte>(value)};
    return cmd.valid() ? Complete : Invalid;
}

SGSettings::Result SGSettings::readInfoInstruments(char byte) {
    Result result = uart.push(byte);
    if (result == Incomplete || strncmp(uart.data, "@HN ", 4) != 0) return Incomplete;
    const char *p = uart.data + 4;
    if (result == Complete && strcmp(p, "BEGIN") == 0) {
        receiving = true;
        received = 0;
        sum = 0;
        return Incomplete;
    }
    if (!receiving) return Incomplete;
    receiving = false;
    if (result == Invalid) return Invalid;

    if (strncmp(p, "END ", 4) == 0) {
        p += 4;
        unsigned count, checksum;
        if (!number(p, HN::MaxInstruments, count) || *p++ != ' ' ||
            !number(p, 65535, checksum) || *p || count != static_cast<unsigned>(received) ||
            checksum != sum) return Invalid;
        memcpy(instruments, staging, received * sizeof(Instrument));
        total = received;
        return Complete;
    }

    unsigned note, gain;
    if (received == HN::MaxInstruments || !number(p, 127, note) || *p++ != ' ' ||
        !number(p, 127, gain) || *p++ != ' ' || !*p || strlen(p) >= HN::NameSize) return Invalid;
    for (int i = 0; i < received; ++i) {
        if (staging[i].nota == note) return Invalid;
    }
    Instrument &inst = staging[received++];
    inst.nota = note;
    inst.gain = gain;
    strcpy(inst.nombre, p);
    sum = HN::catalogSum(sum, uart.data);
    receiving = true;
    return Incomplete;
}
