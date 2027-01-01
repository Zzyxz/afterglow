// save_pack.h: a record of a saved game, packed as zlib data (RFC 1950 and 1951) without the 268 KB of state the game's own packer sets up
// for each one. One block with the fixed codes, a greedy search over a small table. For short records only: on long ones the game's packer
// is better and its set-up does not matter. No Windows and nothing of the game in here: hitch/test/save_pack_test.cpp runs it too.
#pragma once
#include <cstdint>
#include <cstring>
namespace savepack {
enum : unsigned { kLeast = 32, kMost = 8192 };
struct Out {
    unsigned char* p; unsigned char* const end; uint64_t bits = 0; unsigned n = 0; bool full = false;
    void Put(uint32_t v, unsigned k) { bits |= (uint64_t)v << n; n += k; while (n >= 8) { if (p < end) *p++ = (unsigned char)bits; else full = true; bits >>= 8; n -= 8; } }
};
static inline uint32_t Turned(uint32_t v, unsigned k) { uint32_t r = 0; while (k--) { r = r << 1 | (v & 1); v >>= 1; } return r; }   // codes go out from their top bit, numbers from their lowest
struct Tables {
    uint16_t lit[288]; uint8_t litBits[288], dist[30]; uint16_t lenCode[259], lenBase[29], distBase[30]; uint8_t lenExtra[29], distExtra[30];
    Tables()
    {
        for (unsigned i = 0; i < 288; ++i) { const unsigned k = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8, v = i < 144 ? 0x30 + i : i < 256 ? 0x190 + i - 144 : i < 280 ? i - 256 : 0xc0 + i - 280; litBits[i] = (uint8_t)k; lit[i] = (uint16_t)Turned(v, k); }
        unsigned at = 3; for (unsigned c = 0; c < 28; ++c) { lenExtra[c] = (uint8_t)(c < 8 ? 0 : (c - 4) / 4); lenBase[c] = (uint16_t)at; for (unsigned j = 0; j < 1u << lenExtra[c] && at < 259; ++j) lenCode[at++] = (uint16_t)c; }
        lenExtra[28] = 0; lenBase[28] = 258; lenCode[258] = 28;
        at = 1; for (unsigned c = 0; c < 30; ++c) { distExtra[c] = (uint8_t)(c < 4 ? 0 : c / 2 - 1); distBase[c] = (uint16_t)at; at += 1u << distExtra[c]; dist[c] = (uint8_t)Turned(c, 5); }
    }
};
// n bytes packed into at most `room`; 0: they do not get smaller than that (the game then saves them as they are).
static unsigned Pack(const unsigned char* in, unsigned n, unsigned char* out, unsigned room)
{
    static const Tables t; if (n > kMost || room < 8) return 0;
    uint16_t last[2048]; memset(last, 0, sizeof last);   // place + 1 of the last four bytes with this hash
    Out o{ out, out + room - 4 }; *o.p++ = 0x78; *o.p++ = 0x01; o.Put(3, 3);   // the last block, fixed codes
    unsigned i = 0;
    while (i < n && !o.full) {
        unsigned len = 0, far_ = 0;
        if (i + 4 <= n) {
            uint32_t v; memcpy(&v, in + i, 4); uint16_t& slot = last[v * 2654435761u >> 21]; const unsigned was = slot; slot = (uint16_t)(i + 1);
            if (was && !memcmp(in + was - 1, in + i, 4)) { far_ = i - (was - 1); len = 4; const unsigned most = n - i < 258 ? n - i : 258; while (len < most && in[i + len] == in[i + len - far_]) ++len; }
        }
        if (!len) { o.Put(t.lit[in[i]], t.litBits[in[i]]); ++i; continue; }
        const unsigned c = t.lenCode[len]; o.Put(t.lit[257 + c], t.litBits[257 + c]); o.Put(len - t.lenBase[c], t.lenExtra[c]);
        unsigned d = far_ < 3 ? far_ - 1 : 0; if (far_ >= 3) { unsigned k = 31; const unsigned x = far_ - 1; while (!(x >> k)) --k; d = 2 * k + (x >> (k - 1) & 1); }
        o.Put(t.dist[d], 5); o.Put(far_ - t.distBase[d], t.distExtra[d]);
        for (const unsigned to = i + len; ++i < to; ) if (i + 4 <= n) { uint32_t v; memcpy(&v, in + i, 4); last[v * 2654435761u >> 21] = (uint16_t)(i + 1); }
    }
    o.Put(t.lit[256], t.litBits[256]); if (o.n) o.Put(0, 8 - o.n); if (o.full) return 0;
    uint32_t a = 1, b = 0; for (unsigned k = 0; k < n; ) { const unsigned to = k + 5552 < n ? k + 5552 : n; for (; k < to; ++k) { a += in[k]; b += a; } a %= 65521; b %= 65521; }
    const uint32_t sum = b << 16 | a; for (int k = 3; k >= 0; --k) *o.p++ = (unsigned char)(sum >> 8 * k);
    return (unsigned)(o.p - out);
}
}
