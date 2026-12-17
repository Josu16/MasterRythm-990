#include "Nxac.h"

namespace HNS {
static unsigned read32(const Byte *p, bool little) {
    unsigned v = word(p);
    return little ? v : __builtin_bswap32(v);
}

static unsigned width(unsigned mode) {
    return mode ? 2 + (mode-1)%3 : 0;
}

bool Nxac::open(const Byte *src, unsigned bytes) {
    if (bytes < 32) return false;
    little = read32(src, false) != 0x3a5920b2;
    const Byte *p = src;
    if (little) {
        if (bytes < 296) return false;
        const char signature[] = "NXAC v1.1";
        for (unsigned i = 0; i < 9; ++i)
            if (src[i] != signature[i]) return false;
        p += 256;
        if (word(p) != 0x3a5920b3) return false;
    }
    channels = read32(p+4, little);
    frames = read32(p+8, little);
    constexpr unsigned hz = 0x472c4400; // 44100.0f
    if ((channels != 1 && channels != 2) || !frames || frames > Rate*600 ||
        read32(p+12, little) != 2048 || read32(p+16, little) != Frames ||
        read32(p+20, little) != hz) return false;
    unsigned rows = (frames+2047)/2048, t = read32(p+24, little);
    unsigned a = little ? word(p+32) : read32(p+28, false);
    if (t > bytes || a > bytes || rows*16 > bytes-t) return false;
    unsigned length;
    if (little) {
        length = word(p+36);
        if (word(p+28) != rows*16 || length > bytes-a ||
            !((t == 296 && t+rows*16 == a && a+length == bytes) ||
              (a == 296 && a+length == t && t+rows*16 == bytes))) return false;
    } else {
        if (a != 32 || t < a || t+rows*16 != bytes) return false;
        length = t-a;
    }

    // Validación completa una sola vez al cargar. Todo subbloque es accesible
    // en O(1), incluso cuando el primer frame pedido es el de una donante.
    unsigned pos = 0;
    for (unsigned i = 0; i < rows; ++i) {
        const Byte *r = src+t+i*16;
        unsigned m = r[12], s = r[13];
        if (read32(r, little) != hz || read32(r+8, little) != pos ||
            m > 9 || s > 9 || (channels == 1 && s) || r[14] || r[15]) return false;
        pos += 32*(2*((m != 0)+(s != 0)) + 16*(width(m)+width(s)));
        if (pos > length) return false;
    }
    table = src+t;
    data = src+a;
    return pos == length;
}

// Especialización por modo: 4/6/8 bits, directo, primera o segunda diferencia.
// El orden float32 de las sumas es parte del códec. Compilar sin contracción FMA.
template<unsigned Mode>
static void unpack(const Scales &scales, const Byte *h, const Byte *p, unsigned stride, float *out) {
    constexpr unsigned bits = 4 + 2*((Mode-1)%3);
    constexpr unsigned mask = (1u << bits)-1;
    const float base = scales.anchor[h[1]];
    const float step = scales.step[h[0]] / (1u << bits);
    float x = base, slope = 0;
    for (unsigned g = 0; g < 16; ++g) {
        unsigned codes = (unsigned(p[0]) << 8) | p[1];
        if (bits >= 6) codes = (codes << 8) | p[2];
        if (bits == 8) codes = (codes << 8) | p[3];
        for (int j = 3; j >= 0; --j) {
            float delta = (float((codes >> (j*bits)) & mask) - 0.5f*mask)*step;
            if (Mode >= 7) { slope += delta; x += slope; }
            else if (Mode >= 4) x += delta;
            else x = base+delta;
            *out++ = x;
        }
        if (g != 15) p += stride;
    }
}

static void silent(const Scales &, const Byte *, const Byte *, unsigned, float *out) {
    for (unsigned i = 0; i < Frames; ++i) out[i] = 0;
}

void Nxac::decode(const Scales &scales, unsigned frame, float *left, float *right) const {
    static constexpr decltype(&silent) modes[] = {
        silent, unpack<1>, unpack<2>, unpack<3>, unpack<4>, unpack<5>,
        unpack<6>, unpack<7>, unpack<8>, unpack<9>
    };
    const Byte *r = table + (frame/2048)*16;
    unsigned m = r[12], s = r[13];
    unsigned wm = width(m), stride = wm + width(s);
    unsigned hdr = 2*((m != 0)+(s != 0));
    const Byte *sub = data + read32(r+8, little) + ((frame/Frames)%32)*(hdr+16*stride);
    modes[m](scales, sub, sub+hdr, stride, left);
    if (channels == 1 || !s) {
        for (unsigned i = 0; i < Frames; ++i) right[i] = left[i];
    } else {
        modes[s](scales, sub+(m ? 2 : 0), sub+hdr+wm, stride, right);
        for (unsigned i = 0; i < Frames; ++i) {
            float mid = left[i], side = right[i];
            left[i] = mid+side;
            right[i] = mid-side;
        }
    }
}
}
