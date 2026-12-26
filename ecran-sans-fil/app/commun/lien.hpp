// Canal unique entre le PC et la télé, sans entrée-sortie : l'appelant fournit les paquets et l'heure.
//  - Le PC ouvre toujours la conversation : aucune règle de pare-feu n'est nécessaire de son côté.
//  - Association : échange de clés P-256 avec engagement, code à 6 chiffres comparé par l'utilisateur.
//  - Ensuite : AES-256-GCM, une clé par sens, anti-rejeu, renvoi des paquets perdus sur demande.
#pragma once
#include "crypto.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace tvson {
using Bytes = std::vector<uint8_t>;
using Key = std::array<uint8_t, 32>;
using Id = std::array<uint8_t, 8>;
constexpr uint16_t kPort = 47611;
constexpr size_t kMaxPlain = 1360, kOverhead = 28;   // 1388 octets d'UDP au plus

template <class T> void put(Bytes& b, T v) { for (size_t i = 0; i < sizeof(T); ++i) b.push_back(uint8_t(uint64_t(v) >> (8 * i))); }
struct Reader {
    const uint8_t* p; size_t n; bool ok = true;
    template <class T> T get() { if (n < sizeof(T)) { ok = false; n = 0; return T{}; } uint64_t v = 0; for (size_t i = 0; i < sizeof(T); ++i) v |= uint64_t(p[i]) << (8 * i); p += sizeof(T); n -= sizeof(T); return T(v); }
    bool raw(uint8_t* o, size_t k) { if (n < k) { ok = false; n = 0; return false; } std::memcpy(o, p, k); p += k; n -= k; return true; }
};

enum Wire : uint8_t { kFind = 1, kHere, kPair1, kPair2, kPair3, kPairTv, kPairPc, kHello = 10, kChallenge, kAuth, kSecure = 20 };

inline Key mac(const Key& k, const char* label, std::initializer_list<Bytes> parts = {}) {
    Bytes b(label, label + std::strlen(label) + 1);
    for (const Bytes& p : parts) { put<uint32_t>(b, uint32_t(p.size())); b.insert(b.end(), p.begin(), p.end()); }
    Key o{}; if (!crypto::hmac(k.data(), b.data(), b.size(), o.data())) std::abort();
    return o;
}
inline bool same(const uint8_t* a, const uint8_t* b, size_t n) { uint8_t d = 0; while (n--) d |= uint8_t(*a++ ^ *b++); return d == 0; }
inline Id idOf(const Key& psk) { Key m = mac(psk, "id"); Id i; std::copy_n(m.begin(), 8, i.begin()); return i; }

struct LinkStats { uint64_t received = 0, missing = 0, recovered = 0, abandoned = 0, sent = 0, resent = 0, rejected = 0, bytes = 0; };

// Session chiffrée établie. Un objet par connexion.
class Secure {
public:
    static constexpr uint64_t kWindow = 8192;
    using Send = std::function<void(const uint8_t*, size_t)>;

    void start(const Key& psk, const Bytes& na, const Bytes& nb, bool pc) {
        *this = Secure();
        const Key a = mac(psk, "pc vers tele", {na, nb}), b = mac(psk, "tele vers pc", {na, nb}), s = mac(psk, "session", {na, nb});
        tx_.key((pc ? a : b).data()); rx_.key((pc ? b : a).data());
        std::memcpy(sid_, s.data(), 4); up_ = true; keep_ = pc;
        seen_.assign(kWindow, 0);
        if (keep_) ring_.assign(kWindow, Bytes());
    }
    bool up() const { return up_; }
    void stop() { up_ = false; }
    bool mine(const uint8_t* d, size_t n) const { return up_ && n >= kOverhead && d[0] == 'T' && d[1] == kSecure && std::memcmp(d + 4, sid_, 4) == 0; }

    void send(const uint8_t* d, size_t n, const Send& out) {
        if (!up_ || n > kMaxPlain) return;
        const uint64_t c = ++txCtr_;
        Bytes p(12 + n + 16); header(p.data(), c);
        uint8_t nn[12]; nonce(nn, c);
        if (!tx_.seal(nn, p.data(), 12, d, n, p.data() + 12)) return;
        out(p.data(), p.size()); ++st_.sent; st_.bytes += p.size();
        if (keep_) ring_[c % kWindow] = std::move(p);
    }
    void send(const Bytes& b, const Send& out) { send(b.data(), b.size(), out); }

    // Paquet reçu. true si neuf et authentique, texte clair dans plain.
    bool receive(const uint8_t* d, size_t n, int64_t nowUs, Bytes& plain) {
        const uint64_t lo = uint64_t(d[8]) | uint64_t(d[9]) << 8 | uint64_t(d[10]) << 16 | uint64_t(d[11]) << 24;
        uint64_t c = (max_ & ~0xffffffffull) | lo;                    // compteur 32 bits étendu
        if (c + 0x80000000ull < max_) c += 0x100000000ull; else if (c > max_ + 0x80000000ull && c >= 0x100000000ull) c -= 0x100000000ull;
        if (c == 0 || (max_ >= kWindow && c <= max_ - kWindow) || (c <= max_ && seen_[c % kWindow] == c)) { ++st_.rejected; return false; }
        uint8_t nn[12]; nonce(nn, c); plain.resize(n - kOverhead);
        uint8_t dummy; uint8_t* o = plain.empty() ? &dummy : plain.data();
        if (!rx_.open(nn, d, 12, d + 12, n - 12, o)) { ++st_.rejected; return false; }
        if (c > max_) {
            const uint64_t from = c - max_ > 2048 ? c - 2048 : max_ + 1;
            for (uint64_t k = from; k < c; ++k) { miss_.push_back({k, nowUs, 0, 0}); ++st_.missing; }
            max_ = c;
        } else for (size_t i = 0; i < miss_.size(); ++i) if (miss_[i].c == c) { miss_.erase(miss_.begin() + long(i)); ++st_.recovered; break; }
        seen_[c % kWindow] = c; ++st_.received; lastRx_ = nowUs;
        return true;
    }
    // Paquets à redemander maintenant (au plus 200). giveUpUs : âge au-delà duquel on renonce.
    std::vector<uint32_t> wanted(int64_t nowUs, int64_t rttUs, int64_t giveUpUs) {
        std::vector<uint32_t> w;
        const int64_t again = std::max<int64_t>(8000, rttUs * 3 / 2);
        while (!miss_.empty() && nowUs - miss_.front().at > giveUpUs) { miss_.pop_front(); ++st_.abandoned; }
        for (Miss& m : miss_) {
            if (w.size() >= 200) break;
            if (nowUs - m.at < 1500 || (m.tries && nowUs - m.last < again)) continue;   // 1,5 ms de tolérance au désordre
            m.last = nowUs; ++m.tries; w.push_back(uint32_t(m.c));
        }
        return w;
    }
    void resend(uint32_t c, const Send& out) {
        const Bytes& p = ring_[c % kWindow];
        if (keep_ && p.size() > 12 && (uint32_t(p[8]) | uint32_t(p[9]) << 8 | uint32_t(p[10]) << 16 | uint32_t(p[11]) << 24) == c) { out(p.data(), p.size()); ++st_.resent; }
    }
    int64_t lastRxUs() const { return lastRx_; }
    void touch(int64_t nowUs) { lastRx_ = nowUs; }
    const LinkStats& stats() const { return st_; }

private:
    struct Miss { uint64_t c; int64_t at, last; int tries; };
    void header(uint8_t* h, uint64_t c) const { h[0] = 'T'; h[1] = kSecure; h[2] = h[3] = 0; std::memcpy(h + 4, sid_, 4); for (int i = 0; i < 4; ++i) h[8 + i] = uint8_t(c >> (8 * i)); }
    void nonce(uint8_t* n, uint64_t c) const { std::memcpy(n, sid_, 4); for (int i = 0; i < 8; ++i) n[4 + i] = uint8_t(c >> (8 * i)); }
    crypto::Gcm tx_, rx_; uint8_t sid_[4]{}; bool up_ = false, keep_ = false;
    uint64_t txCtr_ = 0, max_ = 0; int64_t lastRx_ = 0;
    std::vector<uint64_t> seen_; std::vector<Bytes> ring_; std::deque<Miss> miss_; LinkStats st_;
};

inline Bytes wire(uint8_t type) { return Bytes{'T', type}; }
inline Bytes rnd(size_t n) { Bytes b(n); if (!crypto::random(b.data(), n)) std::abort(); return b; }
inline void add(Bytes& b, const uint8_t* p, size_t n) { b.insert(b.end(), p, p + n); }
inline std::string clean(const uint8_t* p, size_t n) { std::string s; for (size_t i = 0; i < n && p[i]; ++i) s += p[i] < 32 || p[i] == '"' || p[i] == '\\' || p[i] == '<' ? '?' : char(p[i]); return s; }

struct PairResult { Key psk{}; std::string code; };
inline PairResult derive(const uint8_t* shared, const Bytes& pcPart, const Bytes& tvPart) {
    Key z; std::copy_n(shared, 32, z.begin());
    PairResult r; r.psk = mac(z, "cle durable", {pcPart, tvPart});
    const Key s = mac(z, "code", {pcPart, tvPart});
    const uint32_t v = (uint32_t(s[0]) << 24 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 8 | s[3]) % 1000000;
    char t[8]; std::snprintf(t, sizeof t, "%06u", unsigned(v)); r.code = t;
    return r;
}

// ---------------- côté PC ----------------
class PcLink {
public:
    using Send = Secure::Send;
    enum class Pairing { None, Waiting, Code, Done, Failed };
    Secure sec;

    static Bytes find(const Bytes& nonce8) { Bytes b = wire(kFind); add(b, nonce8.data(), 8); return b; }

    // Association
    bool pair(const std::string& pcName, const Send& out) {
        if (!dh_.generate()) return false;
        nonce_ = rnd(32); mine_.assign(dh_.pub, dh_.pub + 64); add(mine_, nonce_.data(), 32);
        uint8_t h[32]; if (!crypto::sha256(mine_.data(), mine_.size(), h)) return false;
        pairMsg_ = wire(kPair1); add(pairMsg_, h, 32);
        for (size_t i = 0; i < 32; ++i) pairMsg_.push_back(i < pcName.size() && i < 31 ? uint8_t(pcName[i]) : 0);
        pairing_ = Pairing::Waiting; typed_ = tvOk_ = false; out(pairMsg_.data(), pairMsg_.size());
        return true;
    }
    Pairing pairing() const { return pairing_; }
    // Code lu sur la télé et tapé sur le PC. Un code faux annule tout.
    bool enterCode(const std::string& c, const Send& out) {
        if (pairing_ != Pairing::Code) return false;
        if (c != pr_.code) { pairing_ = Pairing::Failed; return false; }
        typed_ = true; pairMsg_ = wire(kPairPc); const Key m = mac(pr_.psk, "pc accepte"); add(pairMsg_, m.data(), 32); out(pairMsg_.data(), pairMsg_.size()); finish();
        return true;
    }
    const Key& psk() const { return pr_.psk; }
    const std::string& expectedCode() const { return pr_.code; }   // pour les tests

    // Connexion
    void connect(const Key& psk, const Send& out) { psk_ = psk; na_ = rnd(16); sec.stop(); hello_ = wire(kHello); const Id i = idOf(psk); add(hello_, i.data(), 8); add(hello_, na_.data(), 16); auth_.clear(); connecting_ = true; out(hello_.data(), hello_.size()); }
    void disconnect() { connecting_ = false; sec.stop(); }
    // À appeler toutes les 250 ms environ : relance ce qui n'a pas eu de réponse.
    void retry(const Send& out) {
        if (connecting_ && !sec.up()) out(hello_.data(), hello_.size());
        if (pairing_ == Pairing::Waiting || (pairing_ == Pairing::Code && typed_)) out(pairMsg_.data(), pairMsg_.size());
    }
    // true si plain contient un message chiffré valide.
    bool receive(const uint8_t* d, size_t n, int64_t nowUs, Bytes& plain, const Send& out) {
        if (n < 2 || d[0] != 'T') return false;
        if (sec.mine(d, n)) return sec.receive(d, n, nowUs, plain);
        Reader r{d + 2, n - 2};
        if (d[1] == kPair2 && pairing_ == Pairing::Waiting && r.n == 96) {
            const Bytes tv(r.p, r.p + 96); uint8_t z[32];
            if (!dh_.shared(tv.data(), z)) { pairing_ = Pairing::Failed; return false; }
            pr_ = derive(z, mine_, tv); reveal_ = wire(kPair3); add(reveal_, mine_.data(), 96); out(reveal_.data(), reveal_.size()); pairing_ = Pairing::Code;
        } else if (d[1] == kPair2 && pairing_ == Pairing::Code) out(reveal_.data(), reveal_.size());
        else if (d[1] == kPairTv && pairing_ == Pairing::Code && r.n == 32 && same(r.p, mac(pr_.psk, "tele accepte").data(), 32)) { tvOk_ = true; finish(); }
        else if (d[1] == kChallenge && connecting_ && r.n == 48) {
            const Bytes nb(r.p, r.p + 16);
            if (!same(r.p + 16, mac(psk_, "tele", {na_, nb}).data(), 32)) return false;
            if (!sec.up()) { sec.start(psk_, na_, nb, true); sec.touch(nowUs); auth_ = wire(kAuth); const Id i = idOf(psk_); add(auth_, i.data(), 8); const Key m = mac(psk_, "pc", {na_, nb}); add(auth_, m.data(), 32); nb_ = nb; }
            if (nb == nb_) out(auth_.data(), auth_.size());
        }
        return false;
    }
    void repeatAuth(const Send& out) { if (!auth_.empty()) out(auth_.data(), auth_.size()); }

private:
    void finish() { if (typed_ && tvOk_) pairing_ = Pairing::Done; }
    crypto::Ecdh dh_; Bytes nonce_, mine_, pairMsg_, reveal_, na_, nb_, hello_, auth_; PairResult pr_; Pairing pairing_ = Pairing::None;
    bool typed_ = false, tvOk_ = false, connecting_ = false; Key psk_{};
};

// ---------------- côté télé ----------------
class TvLink {
public:
    using Send = Secure::Send;
    enum class Pairing { None, Waiting, Code, Done };
    Secure sec;
    std::vector<Key> known;        // PC déjà associés
    bool allowPairing = true;      // seulement quand l'écran d'accueil de l'appli est affiché
    std::string name = "Télé";

    Pairing pairing() const { return pairing_; }
    const std::string& code() const { return pr_.code; }
    const std::string& pcName() const { return pc_; }
    void accept(const Send& out) { if (pairing_ == Pairing::Code) { accepted_ = true; sendOk(out); finish(); } }   // OK sur la télécommande
    void refuse() { pairing_ = Pairing::None; }
    bool takeNewKey(Key& k) { if (pairing_ != Pairing::Done || taken_) return false; taken_ = true; k = pr_.psk; known.push_back(k); return true; }
    bool justConnected() { const bool j = fresh_; fresh_ = false; return j; }

    bool receive(const uint8_t* d, size_t n, int64_t nowUs, Bytes& plain, const Send& out) {
        if (n < 2 || d[0] != 'T') return false;
        if (sec.mine(d, n)) return sec.receive(d, n, nowUs, plain);
        Reader r{d + 2, n - 2};
        if (d[1] == kFind && r.n == 8) {
            Bytes b = wire(kHere); add(b, r.p, 8); b.push_back(allowPairing); add(b, reinterpret_cast<const uint8_t*>(name.data()), std::min<size_t>(name.size(), 40)); out(b.data(), b.size());
        } else if (d[1] == kPair1 && r.n == 64 && allowPairing) {
            if ((pairing_ == Pairing::Waiting || pairing_ == Pairing::Code) && std::memcmp(commit_, r.p, 32) != 0 && nowUs - pairAt_ < 60000000) return false;  // une association à la fois
            if (pairing_ == Pairing::None || pairing_ == Pairing::Done || std::memcmp(commit_, r.p, 32) != 0) {
                if (nowUs - pairAt_ < 2000000 && pairAt_) return false;       // pas de rafale d'essais
                std::memcpy(commit_, r.p, 32); pc_ = clean(r.p + 32, 31);
                if (!dh_.generate()) return false;
                const Bytes nn = rnd(32); mine_.assign(dh_.pub, dh_.pub + 64); add(mine_, nn.data(), 32);
                pairing_ = Pairing::Waiting; pairAt_ = nowUs; accepted_ = pcOk_ = taken_ = false;
            }
            Bytes b = wire(kPair2); add(b, mine_.data(), 96); out(b.data(), b.size());
        } else if (d[1] == kPair3 && r.n == 96 && pairing_ == Pairing::Waiting) {
            uint8_t h[32], z[32]; const Bytes pc(r.p, r.p + 96);
            if (!crypto::sha256(r.p, 96, h) || !same(h, commit_, 32) || !dh_.shared(r.p, z)) return false;
            pr_ = derive(z, pc, mine_); pairing_ = Pairing::Code;
        } else if (d[1] == kPairPc && r.n == 32 && (pairing_ == Pairing::Code || pairing_ == Pairing::Done) && same(r.p, mac(pr_.psk, "pc accepte").data(), 32)) {
            pcOk_ = true; if (accepted_) sendOk(out);
            finish();
        } else if (d[1] == kHello && r.n == 24) {
            for (const Key& k : known) if (same(idOf(k).data(), r.p, 8)) {
                const Bytes na(r.p + 8, r.p + 24);
                if (na != na_) { na_ = na; nb_ = rnd(16); cand_ = k; }
                Bytes b = wire(kChallenge); add(b, nb_.data(), 16); const Key m = mac(k, "tele", {na_, nb_}); add(b, m.data(), 32); out(b.data(), b.size());
                break;
            }
        } else if (d[1] == kAuth && r.n == 40 && !nb_.empty() && used_ != nb_ && same(r.p + 8, mac(cand_, "pc", {na_, nb_}).data(), 32)) {
            used_ = nb_; sec.start(cand_, na_, nb_, false); sec.touch(nowUs); fresh_ = true;
        }
        return false;
    }

private:
    void sendOk(const Send& out) { Bytes b = wire(kPairTv); const Key m = mac(pr_.psk, "tele accepte"); add(b, m.data(), 32); out(b.data(), b.size()); }
    void finish() { if (accepted_ && pcOk_) pairing_ = Pairing::Done; }
    crypto::Ecdh dh_; Bytes mine_, na_, nb_, used_; uint8_t commit_[32]{}; PairResult pr_; Pairing pairing_ = Pairing::None; std::string pc_;
    bool accepted_ = false, pcOk_ = false, taken_ = false, fresh_ = false; int64_t pairAt_ = 0; Key cand_{};
};
}  // namespace tvson
