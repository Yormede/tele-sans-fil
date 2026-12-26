// Façade de chiffrement : BCrypt sous Windows, OpenSSL (libcrypto) sous Android et macOS.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>

namespace tvson::crypto {
bool random(uint8_t* out, size_t n);
bool hmac(const uint8_t key[32], const uint8_t* data, size_t n, uint8_t out[32]);  // HMAC-SHA-256
bool sha256(const uint8_t* data, size_t n, uint8_t out[32]);

class Gcm {  // AES-256-GCM, étiquette de 16 octets à la suite du texte chiffré
public:
    Gcm(); ~Gcm(); Gcm(Gcm&&) noexcept; Gcm& operator=(Gcm&&) noexcept;
    bool key(const uint8_t k[32]);
    bool seal(const uint8_t nonce[12], const uint8_t* aad, size_t an, const uint8_t* in, size_t n, uint8_t* out);
    bool open(const uint8_t nonce[12], const uint8_t* aad, size_t an, const uint8_t* in, size_t n, uint8_t* out);
private:
    struct I; std::unique_ptr<I> i;
};
class Ecdh {  // P-256, clé publique X||Y sur 64 octets
public:
    Ecdh(); ~Ecdh();
    bool generate();
    uint8_t pub[64]{};
    bool shared(const uint8_t peer[64], uint8_t out[32]);
private:
    struct I; std::unique_ptr<I> i;
};
}  // namespace tvson::crypto
