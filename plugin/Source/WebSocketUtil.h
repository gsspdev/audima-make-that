// The two pure pieces of the WebSocket handshake (RFC 6455) and the hand-frame parser.
#pragma once

#include "Engine.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace drift
{
inline std::array<uint8_t, 20> sha1 (const std::string& input)
{
    uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    std::string msg = input;
    const uint64_t bits = (uint64_t) input.size() * 8;
    msg.push_back ((char) 0x80);
    while (msg.size() % 64 != 56)
        msg.push_back (0);
    for (int i = 7; i >= 0; --i)
        msg.push_back ((char) ((bits >> (i * 8)) & 0xff));

    const auto rol = [] (uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    for (size_t off = 0; off < msg.size(); off += 64)
    {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t) (uint8_t) msg[off + i * 4] << 24) | ((uint32_t) (uint8_t) msg[off + i * 4 + 1] << 16)
                   | ((uint32_t) (uint8_t) msg[off + i * 4 + 2] << 8) | (uint32_t) (uint8_t) msg[off + i * 4 + 3];
        for (int i = 16; i < 80; ++i)
            w[i] = rol (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i)
        {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            const uint32_t t = rol (a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol (b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::array<uint8_t, 20> out {};
    for (int i = 0; i < 20; ++i)
        out[(size_t) i] = (uint8_t) (h[i / 4] >> (24 - (i % 4) * 8));
    return out;
}

inline std::string base64 (const uint8_t* data, size_t size)
{
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < size; i += 3)
    {
        const uint32_t n = ((uint32_t) data[i] << 16) | ((i + 1 < size ? (uint32_t) data[i + 1] : 0u) << 8) | (i + 2 < size ? (uint32_t) data[i + 2] : 0u);
        out.push_back (table[(n >> 18) & 63]);
        out.push_back (table[(n >> 12) & 63]);
        out.push_back (i + 1 < size ? table[(n >> 6) & 63] : '=');
        out.push_back (i + 2 < size ? table[n & 63] : '=');
    }
    return out;
}

/** Sec-WebSocket-Accept for a client's Sec-WebSocket-Key. */
inline std::string webSocketAccept (const std::string& key)
{
    const auto digest = sha1 (key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    return base64 (digest.data(), digest.size());
}

/** Parses a tracker frame: "h x1 h1 x2 h2 ..." (mirrored x and height, both 0-1).
    Returns the number of points, or -1 if the text is not a hand frame. */
inline int parseHands (const char* text, Point* out, int maxPoints)
{
    if (text[0] != 'h')
        return -1;
    const char* p = text + 1;
    int n = 0;
    while (n < maxPoints)
    {
        char* end = nullptr;
        const double x = std::strtod (p, &end);
        if (end == p) break;
        p = end;
        const double h = std::strtod (p, &end);
        if (end == p) break;
        p = end;
        if (! (x == x) || ! (h == h)) return -1; // NaN
        out[n].x = clampf ((float) x, 0.0f, 1.0f);
        out[n].h = clampf ((float) h, 0.0f, 1.0f);
        ++n;
    }
    return n;
}
} // namespace drift
