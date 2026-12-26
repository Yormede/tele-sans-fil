#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "crypto.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <cstring>
#ifdef _MSC_VER
#pragma comment(lib, "bcrypt")
#endif
#ifndef BCRYPT_KDF_RAW_SECRET
#define BCRYPT_KDF_RAW_SECRET L"TRUNCATE"
#endif
namespace tvson::crypto {
static bool good(NTSTATUS s) { return s >= 0; }
static PUCHAR mut(const uint8_t* p) { return const_cast<PUCHAR>(p); }
bool random(uint8_t* o, size_t n) { return good(BCryptGenRandom(nullptr, o, ULONG(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG)); }
static BCRYPT_ALG_HANDLE alg(LPCWSTR id, ULONG flags) { BCRYPT_ALG_HANDLE h = nullptr; return good(BCryptOpenAlgorithmProvider(&h, id, nullptr, flags)) ? h : nullptr; }
bool hmac(const uint8_t k[32], const uint8_t* d, size_t n, uint8_t o[32]) {
    static BCRYPT_ALG_HANDLE a = alg(BCRYPT_SHA256_ALGORITHM, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    return a && good(BCryptHash(a, mut(k), 32, mut(d), ULONG(n), o, 32));
}
bool sha256(const uint8_t* d, size_t n, uint8_t o[32]) {
    static BCRYPT_ALG_HANDLE a = alg(BCRYPT_SHA256_ALGORITHM, 0);
    return a && good(BCryptHash(a, nullptr, 0, mut(d), ULONG(n), o, 32));
}
struct Gcm::I { BCRYPT_KEY_HANDLE k = nullptr; ~I() { if (k) BCryptDestroyKey(k); } };
Gcm::Gcm() : i(new I) {} Gcm::~Gcm() = default; Gcm::Gcm(Gcm&&) noexcept = default; Gcm& Gcm::operator=(Gcm&&) noexcept = default;
bool Gcm::key(const uint8_t k[32]) {
    static BCRYPT_ALG_HANDLE a = [] {
        BCRYPT_ALG_HANDLE h = alg(BCRYPT_AES_ALGORITHM, 0);
        if (h) BCryptSetProperty(h, BCRYPT_CHAINING_MODE, PUCHAR(BCRYPT_CHAIN_MODE_GCM), sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
        return h; }();
    i.reset(new I);
    return a && good(BCryptGenerateSymmetricKey(a, &i->k, nullptr, 0, mut(k), 32, 0));
}
bool Gcm::seal(const uint8_t nn[12], const uint8_t* aad, size_t an, const uint8_t* in, size_t n, uint8_t* out) {
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO m; BCRYPT_INIT_AUTH_MODE_INFO(m);
    m.pbNonce = mut(nn); m.cbNonce = 12; m.pbAuthData = mut(aad); m.cbAuthData = ULONG(an); m.pbTag = out + n; m.cbTag = 16;
    ULONG w = 0; return i->k && good(BCryptEncrypt(i->k, mut(in), ULONG(n), &m, nullptr, 0, out, ULONG(n), &w, 0)) && w == n;
}
bool Gcm::open(const uint8_t nn[12], const uint8_t* aad, size_t an, const uint8_t* in, size_t n, uint8_t* out) {
    if (n < 16) return false;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO m; BCRYPT_INIT_AUTH_MODE_INFO(m);
    m.pbNonce = mut(nn); m.cbNonce = 12; m.pbAuthData = mut(aad); m.cbAuthData = ULONG(an); m.pbTag = mut(in + n - 16); m.cbTag = 16;
    ULONG w = 0; return i->k && good(BCryptDecrypt(i->k, mut(in), ULONG(n - 16), &m, nullptr, 0, out, ULONG(n - 16), &w, 0)) && w == n - 16;
}
struct Ecdh::I { BCRYPT_KEY_HANDLE k = nullptr; ~I() { if (k) BCryptDestroyKey(k); } };
static BCRYPT_ALG_HANDLE ec() { static BCRYPT_ALG_HANDLE a = alg(BCRYPT_ECDH_P256_ALGORITHM, 0); return a; }
Ecdh::Ecdh() : i(new I) {} Ecdh::~Ecdh() = default;
bool Ecdh::generate() {
    i.reset(new I); uint8_t b[sizeof(BCRYPT_ECCKEY_BLOB) + 64]; ULONG w = 0;
    if (!ec() || !good(BCryptGenerateKeyPair(ec(), &i->k, 256, 0)) || !good(BCryptFinalizeKeyPair(i->k, 0))
        || !good(BCryptExportKey(i->k, nullptr, BCRYPT_ECCPUBLIC_BLOB, b, sizeof b, &w, 0)) || w != sizeof b) return false;
    std::memcpy(pub, b + sizeof(BCRYPT_ECCKEY_BLOB), 64); return true;
}
bool Ecdh::shared(const uint8_t peer[64], uint8_t out[32]) {
    uint8_t b[sizeof(BCRYPT_ECCKEY_BLOB) + 64]; BCRYPT_ECCKEY_BLOB h{BCRYPT_ECDH_PUBLIC_P256_MAGIC, 32};
    std::memcpy(b, &h, sizeof h); std::memcpy(b + sizeof h, peer, 64);
    BCRYPT_KEY_HANDLE p = nullptr; BCRYPT_SECRET_HANDLE s = nullptr; ULONG w = 0;
    bool r = i->k && good(BCryptImportKeyPair(ec(), nullptr, BCRYPT_ECCPUBLIC_BLOB, &p, b, sizeof b, 0))   // refuse un point hors courbe
        && good(BCryptSecretAgreement(i->k, p, &s, 0)) && good(BCryptDeriveKey(s, BCRYPT_KDF_RAW_SECRET, nullptr, out, 32, &w, 0)) && w == 32;
    if (r) std::reverse(out, out + 32);   // BCrypt rend le secret en petit-boutiste
    if (s) BCryptDestroySecret(s);
    if (p) BCryptDestroyKey(p);
    return r;
}
}  // namespace tvson::crypto
