#include "crypto.hpp"
#include <openssl/ec.h>
#include <openssl/ecdh.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/obj_mac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <cstring>
namespace tvson::crypto {
bool random(uint8_t* o, size_t n) { return RAND_bytes(o, int(n)) == 1; }
bool hmac(const uint8_t k[32], const uint8_t* d, size_t n, uint8_t o[32]) { unsigned w = 0; return HMAC(EVP_sha256(), k, 32, d, n, o, &w) && w == 32; }
bool sha256(const uint8_t* d, size_t n, uint8_t o[32]) { return SHA256(d, n, o) != nullptr; }
struct Gcm::I { EVP_CIPHER_CTX* e = EVP_CIPHER_CTX_new(); EVP_CIPHER_CTX* d = EVP_CIPHER_CTX_new(); bool ok = false; ~I() { EVP_CIPHER_CTX_free(e); EVP_CIPHER_CTX_free(d); } };
Gcm::Gcm() : i(new I) {} Gcm::~Gcm() = default; Gcm::Gcm(Gcm&&) noexcept = default; Gcm& Gcm::operator=(Gcm&&) noexcept = default;
bool Gcm::key(const uint8_t k[32]) {
    return i->ok = EVP_EncryptInit_ex(i->e, EVP_aes_256_gcm(), nullptr, k, nullptr) == 1 && EVP_DecryptInit_ex(i->d, EVP_aes_256_gcm(), nullptr, k, nullptr) == 1;
}
bool Gcm::seal(const uint8_t nn[12], const uint8_t* aad, size_t an, const uint8_t* in, size_t n, uint8_t* out) {
    int w = 0, z = 0;
    return i->ok && EVP_EncryptInit_ex(i->e, nullptr, nullptr, nullptr, nn) == 1 && EVP_EncryptUpdate(i->e, nullptr, &w, aad, int(an)) == 1
        && EVP_EncryptUpdate(i->e, out, &w, in, int(n)) == 1 && EVP_EncryptFinal_ex(i->e, out + w, &z) == 1
        && EVP_CIPHER_CTX_ctrl(i->e, EVP_CTRL_GCM_GET_TAG, 16, out + n) == 1;
}
bool Gcm::open(const uint8_t nn[12], const uint8_t* aad, size_t an, const uint8_t* in, size_t n, uint8_t* out) {
    if (n < 16) return false;
    int w = 0, z = 0; uint8_t tag[16]; std::memcpy(tag, in + n - 16, 16);
    return i->ok && EVP_DecryptInit_ex(i->d, nullptr, nullptr, nullptr, nn) == 1 && EVP_DecryptUpdate(i->d, nullptr, &w, aad, int(an)) == 1
        && EVP_DecryptUpdate(i->d, out, &w, in, int(n - 16)) == 1 && EVP_CIPHER_CTX_ctrl(i->d, EVP_CTRL_GCM_SET_TAG, 16, tag) == 1
        && EVP_DecryptFinal_ex(i->d, out + w, &z) == 1;
}
struct Ecdh::I { EC_KEY* k = nullptr; ~I() { EC_KEY_free(k); } };
Ecdh::Ecdh() : i(new I) {} Ecdh::~Ecdh() = default;
bool Ecdh::generate() {
    i.reset(new I); i->k = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
    if (!i->k || EC_KEY_generate_key(i->k) != 1) return false;
    uint8_t b[65];
    if (EC_POINT_point2oct(EC_KEY_get0_group(i->k), EC_KEY_get0_public_key(i->k), POINT_CONVERSION_UNCOMPRESSED, b, 65, nullptr) != 65) return false;
    std::memcpy(pub, b + 1, 64); return true;
}
bool Ecdh::shared(const uint8_t peer[64], uint8_t out[32]) {
    if (!i->k) return false;
    const EC_GROUP* g = EC_KEY_get0_group(i->k); EC_POINT* p = EC_POINT_new(g); uint8_t b[65]; b[0] = 4; std::memcpy(b + 1, peer, 64);
    bool r = p && EC_POINT_oct2point(g, p, b, 65, nullptr) == 1 && EC_POINT_is_on_curve(g, p, nullptr) == 1 && ECDH_compute_key(out, 32, p, i->k, nullptr) == 32;
    EC_POINT_free(p); return r;
}
}  // namespace tvson::crypto
