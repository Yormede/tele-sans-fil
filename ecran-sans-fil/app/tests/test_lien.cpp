// Association, chiffrement, pertes et son : PC et télé simulés dans le même processus.
#include "../commun/horloge.hpp"
#include "../commun/messages.hpp"
#include <cmath>
#include <memory>
#include <random>
using namespace tvson;
static int ok = 0, ko = 0;
static void check(const char* n, bool c) { c ? ++ok : ++ko; std::printf("%s %s\n", c ? "OK   " : "ECHEC", n); }

struct Net {   // file avec perte, délai et désordre
    std::mt19937 r{5}; double loss = 0; int delay = 2000, jitter = 0; std::multimap<int64_t, Bytes> q; bool cut = false; size_t bytes = 0; std::vector<Bytes>* tap = nullptr;
    void push(const uint8_t* d, size_t n, int64_t now) { if (tap) tap->push_back(Bytes(d, d + n)); bytes += n; if (cut || double(r() % 100000) / 100000 < loss) return; q.insert({now + delay + (jitter ? int(r() % unsigned(jitter)) : 0), Bytes(d, d + n)}); }
    bool pop(Bytes& b, int64_t now) { if (q.empty() || q.begin()->first > now) return false; b = std::move(q.begin()->second); q.erase(q.begin()); return true; }
};
static std::string hex(const uint8_t* p, size_t n) { std::string s; char t[3]; while (n--) { std::snprintf(t, 3, "%02x", *p++); s += t; } return s; }

static void vectors() {
    Key k{}; uint8_t n[12]{}, z[16]{}, o[32]; crypto::Gcm g; g.key(k.data());
    check("AES-256-GCM : vecteur NIST", g.seal(n, nullptr, 0, z, 16, o) && hex(o, 32) == "cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919");
    uint8_t h[32]; const char* a = "abc"; crypto::sha256(reinterpret_cast<const uint8_t*>(a), 3, h); check("SHA-256 : vecteur", hex(h, 4) == "ba7816bf");
    crypto::Ecdh x, y; uint8_t s1[32], s2[32], bad[64]; x.generate(); y.generate(); std::memset(bad, 7, 64);
    check("P-256 : secret commun, point invalide refuse", x.shared(y.pub, s1) && y.shared(x.pub, s2) && same(s1, s2, 32) && !x.shared(bad, s1));
}
static bool pairUp(PcLink& pc, TvLink& tv, Net& a, Net& b, int64_t& t, Key& psk, bool wrong = false) {
    auto sa = [&](const uint8_t* d, size_t n) { a.push(d, n, t); }; auto sb = [&](const uint8_t* d, size_t n) { b.push(d, n, t); };
    Bytes m, p; pc.pair("PC de test", sa); bool typed = false, pressed = false;
    for (int64_t e = t + 20000000; t < e; t += 1000) {
        while (a.pop(m, t)) tv.receive(m.data(), m.size(), t, p, sb);
        while (b.pop(m, t)) pc.receive(m.data(), m.size(), t, p, sa);
        if (t % 250000 == 0) pc.retry(sa);
        if (tv.pairing() == TvLink::Pairing::Code && pc.pairing() == PcLink::Pairing::Code) {
            if (!typed) { typed = true; if (!pc.enterCode(wrong ? (tv.code() == "000000" ? "000001" : "000000") : tv.code(), sa)) return false; }
            if (!pressed) { pressed = true; tv.accept(sb); }
        }
        Key k; if (tv.takeNewKey(k)) psk = k;
        if (pc.pairing() == PcLink::Pairing::Done && tv.pairing() == TvLink::Pairing::Done) return pc.psk() == psk;
    }
    return false;
}
static bool join(PcLink& pc, TvLink& tv, Net& a, Net& b, int64_t& t, const Key& psk) {
    auto sa = [&](const uint8_t* d, size_t n) { a.push(d, n, t); }; auto sb = [&](const uint8_t* d, size_t n) { b.push(d, n, t); };
    Bytes m, p; pc.connect(psk, sa);
    for (int64_t e = t + 10000000; t < e; t += 1000) {
        while (a.pop(m, t)) tv.receive(m.data(), m.size(), t, p, sb);
        while (b.pop(m, t)) pc.receive(m.data(), m.size(), t, p, sa);
        if (t % 250000 == 0) { pc.retry(sa); if (pc.sec.up()) pc.repeatAuth(sa); }
        if (pc.sec.up() && tv.sec.up()) return true;
    }
    return false;
}

static void flow(const char* name, double loss, int jitter, bool cut, double minShown) {
    Net a, b; int64_t t = 1000000; PcLink pc; TvLink tv; Key psk{}; a.loss = b.loss = loss; a.jitter = b.jitter = jitter;
    if (!pairUp(pc, tv, a, b, t, psk) || !join(pc, tv, a, b, t, psk)) { check(name, false); return; }
    auto sa = [&](const uint8_t* d, size_t n) { a.push(d, n, t); }; auto sb = [&](const uint8_t* d, size_t n) { b.push(d, n, t); };
    auto pl = std::make_unique<Player>(Player::Drive::Speaker, 40); Assembler as; Bytes m, p; std::mt19937 r(9);
    uint32_t vid = 0, sent = 0, shown = 0, corrupt = 0, keys = 0; uint32_t blk = 0; bool key = true; int64_t t0 = t, lastKeyReq = 0; std::vector<int16_t> out(480 * 2); std::vector<double> pcm;
    std::vector<int64_t> ages;
    for (; t < t0 + 20000000; t += 500) {
        const int64_t e = t - t0; if (cut) a.cut = b.cut = e > 8000000 && e < 8800000;
        if (e % 16500 == 0) {
            Bytes d(size_t((key ? 200000 : 60000) + r() % 40000)); uint32_t x = vid * 2654435761u + 1; for (auto& c : d) { x = x * 1664525 + 1013904223; c = uint8_t(x >> 24); }
            if (key) ++keys;
            splitVideo(vid, t, key, d.data(), d.size(), [&](const Bytes& q) { pc.sec.send(q, sa); }); key = false; ++vid; ++sent;
        }
        if (e % 5000 == 0) { Block k; k.index = blk; k.captureUs = t - 5000; for (int i = 0; i < kBlock; ++i) k.pcm[2 * i] = k.pcm[2 * i + 1] = int16_t(std::lround(8000 * std::sin(2 * 3.14159265358979 * 1000 * (blk * kBlock + i) / kRate))); ++blk; pc.sec.send(audioMsg(k), sa); }
        while (a.pop(m, t)) if (tv.receive(m.data(), m.size(), t, p, sb) && !p.empty()) { Reader q{p.data() + 1, p.size() - 1}; if (p[0] == kVideo) as.packet(q, t); else if (p[0] == kAudio) { Block k; if (audioFrom(q, k)) pl->put(k); } }
        while (b.pop(m, t)) if (pc.receive(m.data(), m.size(), t, p, sa) && !p.empty()) { Reader q{p.data() + 1, p.size() - 1}; if (p[0] == kNack) while (q.n >= 4) pc.sec.resend(q.get<uint32_t>(), sa); else if (p[0] == kKeyRequest) key = true; }
        auto w = tv.sec.wanted(t, 5000, 300000); if (!w.empty()) { Bytes n{kNack}; for (uint32_t c : w) put(n, c); tv.sec.send(n, sb); }
        while (pl->hasAny() && pl->newest() > pl->firstMissing() && pl->reserveMs() < 12) pl->giveUp(pl->firstMissing());
        Frame f; while (as.pop(f, t, 150000)) { uint32_t x = f.id * 2654435761u + 1; bool good = true; for (auto c : f.data) { x = x * 1664525 + 1013904223; good &= c == uint8_t(x >> 24); } if (!good) ++corrupt; ++shown; ages.push_back(f.readyUs - f.captureUs); }
        if (as.needKey() && t - lastKeyReq > 100000) { lastKeyReq = t; tv.sec.send(Bytes{kKeyRequest}, sb); }
        if (e % 5000 == 0) { pl->render(out.data(), 240); if (e > 1000000) for (int i = 0; i < 240; ++i) pcm.push_back(out[size_t(2 * i)]); }
    }
    double jump = 0; for (size_t i = 1; i < pcm.size(); ++i) jump = std::fmax(jump, std::fabs(pcm[i] - pcm[i - 1]));
    std::sort(ages.begin(), ages.end());
    const LinkStats& s = tv.sec.stats();
    check(name, corrupt == 0 && shown >= sent * minShown && jump < 1200 && (cut || pl->underruns() <= 1));
    std::printf("      images %u/%u, corrompues %u, cles %u, attente p99 %.1f ms ; paquets manquants %llu, recuperes %llu, abandonnes %llu ; son : arrets %llu, blocs perdus %llu, saut max %.0f\n", shown, sent, corrupt, keys, ages.empty() ? 0 : double(ages[ages.size() * 99 / 100]) / 1000,
        (unsigned long long)s.missing, (unsigned long long)s.recovered, (unsigned long long)s.abandoned, (unsigned long long)pl->underruns(), (unsigned long long)pl->lost(), jump);
}

int main() {
    vectors();
    { Net a, b; int64_t t = 1000000; PcLink pc; TvLink tv; Key k{}; check("association sans perte", pairUp(pc, tv, a, b, t, k) && k != Key{});
      std::vector<Bytes> tap; a.tap = &tap; check("connexion", join(pc, tv, a, b, t, k));
      auto sa = [&](const uint8_t* d, size_t n) { a.push(d, n, t); }; auto sb = [](const uint8_t*, size_t) {}; Bytes p, secret(200, 'S'); pc.sec.send(secret, sa); const Bytes last = tap.back();
      bool clear = std::search(last.begin(), last.end(), secret.begin(), secret.begin() + 8) != last.end();
      check("message lu par la tele, illisible sur le reseau", tv.receive(last.data(), last.size(), t, p, sb) && p == secret && !clear);
      check("rejeu refuse", !tv.receive(last.data(), last.size(), t, p, sb));
      pc.sec.send(secret, sa); Bytes bad = tap.back(); bad[30] ^= 1; check("paquet modifie refuse", !tv.receive(bad.data(), bad.size(), t, p, sb));
      Key wrong = k; wrong[0] ^= 1; PcLink spy; Net c, d; TvLink tv2; tv2.known = {k}; int64_t t2 = t; check("inconnu refuse", !join(spy, tv2, c, d, t2, wrong) && !tv2.sec.up()); }
    { Net a, b; a.loss = b.loss = 0.3; int64_t t = 1000000; PcLink pc; TvLink tv; Key k{}; check("association avec 30 % de pertes", pairUp(pc, tv, a, b, t, k) && join(pc, tv, a, b, t, k)); }
    { Net a, b; int64_t t = 1000000; PcLink pc; TvLink tv; Key k{}; check("mauvais code refuse", !pairUp(pc, tv, a, b, t, k, true) && tv.known.empty()); }
    { // Intercepteur : il parle a chacun avec ses propres cles, les codes doivent differer.
      Net n1, n2; int64_t t = 1000000; PcLink pc, evilPc; TvLink tv, evilTv; Bytes m, p;
      auto none = [](const uint8_t*, size_t) {}; std::vector<Bytes> q1, q2, r1, r2; auto to = [](std::vector<Bytes>& v) { return [&v](const uint8_t* d, size_t n) { v.push_back(Bytes(d, d + n)); }; };
      pc.pair("x", to(q1)); evilPc.pair("x", to(q2)); (void)none;
      for (int i = 0; i < 4; ++i) { for (auto& x : std::vector<Bytes>(q1)) evilTv.receive(x.data(), x.size(), t, p, to(r1)); for (auto& x : std::vector<Bytes>(r1)) pc.receive(x.data(), x.size(), t, p, to(q1)); for (auto& x : std::vector<Bytes>(q2)) tv.receive(x.data(), x.size(), t, p, to(r2)); for (auto& x : std::vector<Bytes>(r2)) evilPc.receive(x.data(), x.size(), t, p, to(q2)); }
      check("intercepteur : codes differents", tv.pairing() == TvLink::Pairing::Code && pc.pairing() == PcLink::Pairing::Code && tv.code() != pc.expectedCode()); }
    flow("flux sans perte", 0, 0, false, 0.99);
    flow("flux avec 2 % de pertes et 8 ms de gigue", 0.02, 8000, false, 0.99);
    flow("flux avec 10 % de pertes", 0.10, 3000, false, 0.98);
    flow("coupure de 800 ms puis reprise", 0.01, 3000, true, 0.90);
    { Assembler as; Frame f; bool got = true; const Bytes d(3000, 7);   // reconnexion après une longue diffusion
      auto send = [&](uint32_t id, bool key) { splitVideo(id, id * 16667ll, key, d.data(), d.size(), [&](const Bytes& b) { as.packet(Reader{b.data() + 1, b.size() - 1}, 1); }); };
      send(27000, false); got &= !as.pop(f, 2, 100000) && as.needKey(); send(27001, true); got &= as.pop(f, 3, 100000) && f.id == 27001 && f.key; send(27002, false); got &= as.pop(f, 4, 100000) && f.id == 27002 && !as.needKey();
      check("image reprise au numero 27000, a partir d'une image cle", got); }
    std::printf("%d reussis, %d echoues\n", ok, ko);
    return ko != 0;
}
