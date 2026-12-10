#pragma once

// FH Visuals: Prüfsummen und Signaturen für den Szenen-Katalog.
//   SHA-256/SHA-512 über Windows CNG (BCrypt), Ed25519 (RFC 8032) als kleine eigene Umsetzung nach TweetNaCl
//   (gemeinfrei). Geprüft gegen die Testvektoren aus RFC 8032 und gegen OpenSSL (Tests/VisualsTest.cpp).
// Das Plugin prüft nur (verify); signiert wird mit FhSceneTool beim Erstellen des Katalogs.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fhvis::crypto
{
    using Bytes = std::vector<uint8_t>;

    std::array<uint8_t, 32> sha256 (const void* data, size_t size);
    std::array<uint8_t, 64> sha512 (const void* data, size_t size);
    std::string toHex (const uint8_t* data, size_t size);
    bool fromHex (const std::string& hex, Bytes& out);

    /** Öffentlicher Schlüssel (32 Byte) aus dem 32-Byte-Geheimnis (seed). */
    std::array<uint8_t, 32> ed25519PublicKey (const uint8_t seed[32]);
    /** Signatur (64 Byte) der Nachricht. */
    std::array<uint8_t, 64> ed25519Sign (const uint8_t seed[32], const void* message, size_t size);
    /** true = Signatur gültig (inkl. Prüfung S < L). */
    bool ed25519Verify (const uint8_t publicKey[32], const uint8_t signature[64], const void* message, size_t size);
}
