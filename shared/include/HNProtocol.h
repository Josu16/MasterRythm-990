#pragma once

// Compartido por Arduino y Circle (sin STL ni memoria dinámica).
namespace HN {
using Byte = unsigned char;
constexpr unsigned Baud = 115200;
constexpr int MaxInstruments = 20;
constexpr int NameSize = 50; // Incluye el terminador.
enum Type : Byte { Note = 0xF0, Gain = 0xF1, List = 0xF2 };

struct Command {
    Type type;
    Byte note;
    Byte value;

    bool valid() const {
        if (note > 127 || value > 127) return false;
        switch (type) {
            case Note: return value != 0; // Note On con velocidad 0 equivale a Note Off.
            case Gain: return true;
            case List: return note == 0 && value == 0;
            default: return false;
        }
    }

    Byte checksum() const { return (type + note + value) & 0x7F; }
};

struct Frame {
    Byte bytes[4];
    explicit Frame(Command cmd) : bytes{cmd.type, cmd.note, cmd.value, cmd.checksum()} {}
};

class Parser {
    enum State { NEW_MSG, READ_INST, READ_VALUE, READ_CHECKSUM };
    State state = NEW_MSG;
    Command pending{};

public:
    void reset() { state = NEW_MSG; }

    bool push(Byte b, Command &out) {
        // Ningún dato ni checksum lleva el bit 7. Una cabecera siempre resincroniza.
        if (b & 0x80) {
            state = NEW_MSG;
            if (b == Note || b == Gain || b == List) {
                pending.type = static_cast<Type>(b);
                state = READ_INST;
            }
            return false;
        }
        switch (state) {
            case NEW_MSG: break;
            case READ_INST: pending.note = b; state = READ_VALUE; break;
            case READ_VALUE: pending.value = b; state = READ_CHECKSUM; break;
            case READ_CHECKSUM:
                reset();
                if (pending.valid() && b == pending.checksum()) {
                    out = pending;
                    return true;
                }
                break;
        }
        return false;
    }
};

// Suma de las líneas de instrumento completas, sin CR/LF.
inline unsigned catalogSum(unsigned sum, const char *line) {
    while (*line) sum = (sum + static_cast<Byte>(*line++)) & 0xFFFF;
    return sum;
}
}
