#include "Crypto.h"
#include <cstring>

#include <algorithm>
#ifdef _WIN32
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#pragma comment (lib, "bcrypt.lib")
#endif

namespace fhvis::crypto
{
    namespace
    {
       #ifdef _WIN32
        template <size_t N>
        std::array<uint8_t, N> cngHash (LPCWSTR alg, const void* data, size_t size)
        {
            std::array<uint8_t, N> out {};
            BCRYPT_ALG_HANDLE h = nullptr;
            if (BCryptOpenAlgorithmProvider (&h, alg, nullptr, 0) != 0)
                return out;
            BCryptHash (h, nullptr, 0, (PUCHAR) data, (ULONG) size, out.data(), (ULONG) N);
            BCryptCloseAlgorithmProvider (h, 0);
            return out;
        }
       #else
        // SHA-2 (FIPS 180-4) für Systeme ohne Windows CNG. Die Konstanten sind die Nachkommastellen der Wurzeln der
        // ersten Primzahlen und stehen deshalb nicht als Zahlen hier, sondern werden ganzzahlig berechnet.
        struct Sha2Constants
        {
            uint64_t k[80] {}, h[8] {};

            /** Erste 64 Nachkommabits der n-ten Wurzel (n = 2 oder 3) von p. */
            static uint64_t rootFraction (unsigned p, int n)
            {
                // größtes x mit x^n <= p * 2^(64n), bitweise; Rechnung in 32-Bit-Gliedern
                using Big = std::array<uint32_t, 8>;
                const auto mul = [] (const Big& a, const Big& b)
                {
                    Big r {};
                    for (size_t i = 0; i < 8; ++i)
                    {
                        uint64_t carry = 0;
                        for (size_t j = 0; i + j < 8; ++j)
                        {
                            const uint64_t t = (uint64_t) a[i] * b[j] + r[i + j] + carry;
                            r[i + j] = (uint32_t) t;
                            carry = t >> 32;
                        }
                    }
                    return r;
                };
                Big target {};
                target[(size_t) (2 * n)] = p;
                Big x {};
                for (int bit = 68; bit >= 0; --bit)
                {
                    Big t = x;
                    t[(size_t) (bit / 32)] |= 1u << (bit % 32);
                    const auto square = mul (t, t);
                    const auto power = n == 2 ? square : mul (square, t);
                    if (! std::lexicographical_compare (target.rbegin(), target.rend(), power.rbegin(), power.rend()))
                        x = t;
                }
                return ((uint64_t) x[1] << 32) | x[0];
            }

            Sha2Constants()
            {
                int found = 0;
                for (unsigned p = 2; found < 80; ++p)
                {
                    bool prime = true;
                    for (unsigned d = 2; d * d <= p; ++d) prime = prime && p % d != 0;
                    if (! prime) continue;
                    if (found < 8) h[found] = rootFraction (p, 2);
                    k[found++] = rootFraction (p, 3);
                }
            }
        };

        const Sha2Constants& sha2()   { static const Sha2Constants c; return c; }

        /** Word = uint32_t: SHA-256, uint64_t: SHA-512 (Konstanten von SHA-256 = obere 32 Bit derselben Zahlen). */
        template <typename Word, size_t N>
        std::array<uint8_t, N> sha2Hash (const void* data, size_t size)
        {
            constexpr size_t word = sizeof (Word), block = 16 * word;
            constexpr int rounds = word == 4 ? 64 : 80, shift = word == 4 ? 32 : 0;
            const auto rotr = [] (Word v, int n) { return (Word) ((v >> n) | (v << ((int) word * 8 - n))); };
            constexpr int r[12] = { word == 4 ? 7 : 1, word == 4 ? 18 : 8, word == 4 ? 3 : 7, word == 4 ? 17 : 19, word == 4 ? 19 : 61, word == 4 ? 10 : 6,
                                    word == 4 ? 6 : 14, word == 4 ? 11 : 18, word == 4 ? 25 : 41, word == 4 ? 2 : 28, word == 4 ? 13 : 34, word == 4 ? 22 : 39 };

            std::vector<uint8_t> m ((const uint8_t*) data, (const uint8_t*) data + size);
            m.push_back (0x80);
            while (m.size() % block != block - 8) m.push_back (0);   // die obere Hälfte der Länge bleibt 0
            if (word == 8)   // Längenfeld ist 16 Byte: acht Nullen davor müssen noch in denselben oder nächsten Block passen
            {
                m.resize (size);
                m.push_back (0x80);
                while (m.size() % block != block - 16) m.push_back (0);
                m.insert (m.end(), 8, 0);
            }
            for (int i = 7; i >= 0; --i) m.push_back ((uint8_t) (((uint64_t) size * 8) >> (i * 8)));

            Word h[8];
            for (int i = 0; i < 8; ++i) h[i] = (Word) (sha2().h[i] >> shift);
            for (size_t at = 0; at < m.size(); at += block)
            {
                Word w[80] {};
                for (size_t i = 0; i < block; ++i) w[i / word] = (Word) ((w[i / word] << 8) | m[at + i]);
                for (int i = 16; i < rounds; ++i)
                    w[i] = (Word) (w[i - 16] + (rotr (w[i - 15], r[0]) ^ rotr (w[i - 15], r[1]) ^ (w[i - 15] >> r[2]))
                                   + w[i - 7] + (rotr (w[i - 2], r[3]) ^ rotr (w[i - 2], r[4]) ^ (w[i - 2] >> r[5])));
                Word s[8];
                std::memcpy (s, h, sizeof (s));
                for (int i = 0; i < rounds; ++i)
                {
                    const Word t1 = (Word) (s[7] + (rotr (s[4], r[6]) ^ rotr (s[4], r[7]) ^ rotr (s[4], r[8])) + ((s[4] & s[5]) ^ (~s[4] & s[6]))
                                            + (Word) (sha2().k[i] >> shift) + w[i]);
                    const Word t2 = (Word) ((rotr (s[0], r[9]) ^ rotr (s[0], r[10]) ^ rotr (s[0], r[11])) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2])));
                    for (int j = 7; j > 0; --j) s[j] = s[j - 1];
                    s[4] = (Word) (s[4] + t1);
                    s[0] = (Word) (t1 + t2);
                }
                for (int i = 0; i < 8; ++i) h[i] = (Word) (h[i] + s[i]);
            }
            std::array<uint8_t, N> out {};
            for (size_t i = 0; i < N; ++i) out[i] = (uint8_t) (h[i / word] >> (8 * (word - 1 - i % word)));
            return out;
        }
       #endif

        //==============================================================================================================
        // Ed25519 nach TweetNaCl (gemeinfrei). Feldelemente: 16 Glieder à 16 Bit.
        using i64 = long long;
        using gf = i64[16];

        gf gf0 {}, gf1 { 1 }, D {}, D2 {}, X {}, Y {}, I {};
        const uint8_t L[32] = { 0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
                                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10 };

        void set (gf r, const gf a)   { for (int i = 0; i < 16; ++i) r[i] = a[i]; }

        void car (gf o)
        {
            for (int i = 0; i < 16; ++i)
            {
                o[i] += (1LL << 16);
                const i64 c = o[i] >> 16;
                o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
                o[i] -= c << 16;
            }
        }

        void sel (gf p, gf q, int b)
        {
            const i64 c = ~(i64 (b) - 1);
            for (int i = 0; i < 16; ++i) { const i64 t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; }
        }

        void pack25519 (uint8_t* o, const gf n)
        {
            gf m {}, t;
            set (t, n);
            car (t); car (t); car (t);
            for (int j = 0; j < 2; ++j)
            {
                m[0] = t[0] - 0xffed;
                for (int i = 1; i < 15; ++i)
                {
                    m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
                    m[i - 1] &= 0xffff;
                }
                m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
                const int b = (int) ((m[15] >> 16) & 1);
                m[14] &= 0xffff;
                sel (t, m, 1 - b);
            }
            for (int i = 0; i < 16; ++i) { o[2 * i] = (uint8_t) (t[i] & 0xff); o[2 * i + 1] = (uint8_t) (t[i] >> 8); }
        }

        bool neq (const gf a, const gf b)
        {
            uint8_t c[32], d[32];
            pack25519 (c, a); pack25519 (d, b);
            return std::memcmp (c, d, 32) != 0;
        }

        int par (const gf a)   { uint8_t d[32]; pack25519 (d, a); return d[0] & 1; }

        void unpack25519 (gf o, const uint8_t* n)
        {
            for (int i = 0; i < 16; ++i) o[i] = n[2 * i] + ((i64) n[2 * i + 1] << 8);
            o[15] &= 0x7fff;
        }

        void A (gf o, const gf a, const gf b)   { for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i]; }
        void Z (gf o, const gf a, const gf b)   { for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i]; }

        void M (gf o, const gf a, const gf b)
        {
            i64 t[31] {};
            for (int i = 0; i < 16; ++i)
                for (int j = 0; j < 16; ++j)
                    t[i + j] += a[i] * b[j];
            for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
            for (int i = 0; i < 16; ++i) o[i] = t[i];
            car (o); car (o);
        }

        void S (gf o, const gf a)   { M (o, a, a); }

        void inv25519 (gf o, const gf in)
        {
            gf c; set (c, in);
            for (int a = 253; a >= 0; --a) { S (c, c); if (a != 2 && a != 4) M (c, c, in); }
            set (o, c);
        }

        void pow2523 (gf o, const gf in)
        {
            gf c; set (c, in);
            for (int a = 250; a >= 0; --a) { S (c, c); if (a != 1) M (c, c, in); }
            set (o, c);
        }

        void add (gf p[4], gf q[4])
        {
            gf a, b, c, d, t, e, f, g, h;
            Z (a, p[1], p[0]); Z (t, q[1], q[0]); M (a, a, t);
            A (b, p[0], p[1]); A (t, q[0], q[1]); M (b, b, t);
            M (c, p[3], q[3]); M (c, c, D2);
            M (d, p[2], q[2]); A (d, d, d);
            Z (e, b, a); Z (f, d, c); A (g, d, c); A (h, b, a);
            M (p[0], e, f); M (p[1], h, g); M (p[2], g, f); M (p[3], e, h);
        }

        void cswap (gf p[4], gf q[4], int b)   { for (int i = 0; i < 4; ++i) sel (p[i], q[i], b); }

        void pack (uint8_t* r, gf p[4])
        {
            gf tx, ty, zi;
            inv25519 (zi, p[2]);
            M (tx, p[0], zi); M (ty, p[1], zi);
            pack25519 (r, ty);
            r[31] ^= (uint8_t) (par (tx) << 7);
        }

        void scalarmult (gf p[4], gf q[4], const uint8_t* s)
        {
            set (p[0], gf0); set (p[1], gf1); set (p[2], gf1); set (p[3], gf0);
            for (int i = 255; i >= 0; --i)
            {
                const int b = (s[i / 8] >> (i & 7)) & 1;
                cswap (p, q, b);
                add (q, p);
                add (p, p);
                cswap (p, q, b);
            }
        }

        void scalarbase (gf p[4], const uint8_t* s)
        {
            gf q[4];
            set (q[0], X); set (q[1], Y); set (q[2], gf1); M (q[3], X, Y);
            scalarmult (p, q, s);
        }

        void modL (uint8_t* r, i64 x[64])
        {
            i64 carry, i, j;
            for (i = 63; i >= 32; --i)
            {
                carry = 0;
                for (j = i - 32; j < i - 12; ++j)
                {
                    x[j] += carry - 16 * x[i] * L[j - (i - 32)];
                    carry = (x[j] + 128) >> 8;
                    x[j] -= carry * 256;
                }
                x[j] += carry;
                x[i] = 0;
            }
            carry = 0;
            for (j = 0; j < 32; ++j)
            {
                x[j] += carry - (x[31] >> 4) * L[j];
                carry = x[j] >> 8;
                x[j] &= 255;
            }
            for (j = 0; j < 32; ++j) x[j] -= carry * L[j];
            for (i = 0; i < 32; ++i) { x[i + 1] += x[i] >> 8; r[i] = (uint8_t) (x[i] & 255); }
        }

        void reduce (uint8_t* r)
        {
            i64 x[64];
            for (int i = 0; i < 64; ++i) x[i] = (i64) r[i];
            for (int i = 0; i < 64; ++i) r[i] = 0;
            modL (r, x);
        }

        int unpackneg (gf r[4], const uint8_t p[32])
        {
            gf t, chk, num, den, den2, den4, den6;
            set (r[2], gf1);
            unpack25519 (r[1], p);
            S (num, r[1]); M (den, num, D); Z (num, num, r[2]); A (den, r[2], den);
            S (den2, den); S (den4, den2); M (den6, den4, den2); M (t, den6, num); M (t, t, den);
            pow2523 (t, t); M (t, t, num); M (t, t, den); M (t, t, den); M (r[0], t, den);
            S (chk, r[0]); M (chk, chk, den);
            if (neq (chk, num)) M (r[0], r[0], I);
            S (chk, r[0]); M (chk, chk, den);
            if (neq (chk, num)) return -1;
            if (par (r[0]) == (p[31] >> 7)) Z (r[0], gf0, r[0]);
            M (r[3], r[0], r[1]);
            return 0;
        }

        /** Konstanten aus ihrer Definition berechnen (keine abgeschriebenen Zahlen): d = -121665/121666, I = sqrt(-1),
            Basispunkt y = 4/5 mit geradem x. */
        struct Init
        {
            Init()
            {
                gf a {}, b {}, t;
                a[0] = 121665; b[0] = 121666;
                inv25519 (t, b); M (t, t, a); Z (D, gf0, t);
                A (D2, D, D);
                // I = 2^((p-1)/4) = 2^(2^253 - 5): Bits 0..252 gesetzt außer Bit 2
                gf two {}; two[0] = 2;
                gf r; set (r, gf1);
                for (int bit = 252; bit >= 0; --bit) { S (r, r); if (bit != 2) M (r, r, two); }
                set (I, r);
                gf four {}, five {}, i5; four[0] = 4; five[0] = 5;
                inv25519 (i5, five); M (Y, four, i5);
                uint8_t yb[32]; pack25519 (yb, Y);   // Vorzeichenbit 0 → unpackneg liefert -x mit ungerader Parität
                gf q[4];
                unpackneg (q, yb);
                Z (X, gf0, q[0]);
            }
        };
        const Init init;

        void hashParts (uint8_t out[64], std::initializer_list<std::pair<const void*, size_t>> parts)
        {
            std::vector<uint8_t> buf;
            for (auto& p : parts) buf.insert (buf.end(), (const uint8_t*) p.first, (const uint8_t*) p.first + p.second);
            const auto h = sha512 (buf.data(), buf.size());
            std::memcpy (out, h.data(), 64);
        }
    }

   #ifdef _WIN32
    std::array<uint8_t, 32> sha256 (const void* data, size_t size)   { return cngHash<32> (BCRYPT_SHA256_ALGORITHM, data, size); }
    std::array<uint8_t, 64> sha512 (const void* data, size_t size)   { return cngHash<64> (BCRYPT_SHA512_ALGORITHM, data, size); }
   #else
    std::array<uint8_t, 32> sha256 (const void* data, size_t size)   { return sha2Hash<uint32_t, 32> (data, size); }
    std::array<uint8_t, 64> sha512 (const void* data, size_t size)   { return sha2Hash<uint64_t, 64> (data, size); }
   #endif

    std::string toHex (const uint8_t* d, size_t n)
    {
        static const char* hx = "0123456789abcdef";
        std::string s;
        s.reserve (n * 2);
        for (size_t i = 0; i < n; ++i) { s += hx[d[i] >> 4]; s += hx[d[i] & 15]; }
        return s;
    }

    bool fromHex (const std::string& hex, Bytes& out)
    {
        auto v = [] (char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        if (hex.size() % 2 != 0) return false;
        out.clear();
        for (size_t i = 0; i < hex.size(); i += 2)
        {
            const int a = v (hex[i]), b = v (hex[i + 1]);
            if (a < 0 || b < 0) return false;
            out.push_back ((uint8_t) (a * 16 + b));
        }
        return true;
    }

    std::array<uint8_t, 32> ed25519PublicKey (const uint8_t seed[32])
    {
        auto d = sha512 (seed, 32);
        d[0] &= 248; d[31] &= 127; d[31] |= 64;
        gf p[4];
        scalarbase (p, d.data());
        std::array<uint8_t, 32> pk {};
        pack (pk.data(), p);
        return pk;
    }

    std::array<uint8_t, 64> ed25519Sign (const uint8_t seed[32], const void* message, size_t size)
    {
        auto d = sha512 (seed, 32);
        d[0] &= 248; d[31] &= 127; d[31] |= 64;
        const auto pk = ed25519PublicKey (seed);

        uint8_t r[64], h[64];
        hashParts (r, { { d.data() + 32, 32 }, { message, size } });
        reduce (r);
        gf p[4];
        scalarbase (p, r);
        std::array<uint8_t, 64> sig {};
        pack (sig.data(), p);
        hashParts (h, { { sig.data(), 32 }, { pk.data(), 32 }, { message, size } });
        reduce (h);
        i64 x[64] {};
        for (int i = 0; i < 32; ++i) x[i] = (i64) r[i];
        for (int i = 0; i < 32; ++i)
            for (int j = 0; j < 32; ++j)
                x[i + j] += h[i] * (i64) d[(size_t) j];
        modL (sig.data() + 32, x);
        return sig;
    }

    bool ed25519Verify (const uint8_t publicKey[32], const uint8_t signature[64], const void* message, size_t size)
    {
        // S < L (keine formbaren Signaturen)
        for (int i = 31; i >= 0; --i)
        {
            if (signature[32 + i] < L[i]) break;
            if (signature[32 + i] > L[i] || i == 0) return false;
        }
        gf p[4], q[4];
        if (unpackneg (q, publicKey) != 0)
            return false;
        uint8_t h[64];
        hashParts (h, { { signature, 32 }, { publicKey, 32 }, { message, size } });
        reduce (h);
        scalarmult (p, q, h);
        scalarbase (q, signature + 32);
        add (p, q);
        uint8_t t[32];
        pack (t, p);
        return std::memcmp (t, signature, 32) == 0;
    }
}
