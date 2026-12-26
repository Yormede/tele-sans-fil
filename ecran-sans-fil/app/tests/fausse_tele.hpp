// Écran et haut-parleur simulés : décodage 14 ms, sortie son 88 ms.
// ECRAN=délai en µs simule en plus un affichage à 59,94 Hz qui relève les images avec ce délai et annonce leur heure.
#pragma once
#include "../pc/com.hpp"
#include "../commun/recepteur.hpp"
#include <cstdio>
#include <thread>
using namespace tvson;
struct FakeDecoder : VideoDecoder {
    std::deque<std::pair<uint32_t, int64_t>> q; int shows = 0; uint32_t last = 0; bool ordered = true, keyed = false; std::map<uint32_t, int64_t> cap; std::vector<int64_t> at; FILE* f = nullptr; int held = 0, maxHeld = 0; int64_t busy = 0;
    // BLOQUE=s : au bout de s secondes, plus rien ne sort ; GUERIT=n : la n-ième relance (décodeurs ouverts) débloque. OUVRE=ms : durée d'ouverture.
    const int64_t block = getenv("BLOQUE") ? atoll(getenv("BLOQUE")) * 1000000 : 0, born = nowUs(); const int heal = getenv("GUERIT") ? atoi(getenv("GUERIT")) : 1, slow = getenv("OUVRE") ? atoi(getenv("OUVRE")) : 0; int opens = 0; bool healed = false;
    // HDRFIGE=n : comme la vraie télé, plus rien ne sort après n images HDR tant que la surface n'est pas remplacée (rouvrir le décodeur ne suffit pas).
    const int hdrStop = getenv("HDRFIGE") ? atoi(getenv("HDRFIGE")) : 0; int hdrOut = 0; bool freshSurface = false; int64_t t0 = nowUs(), firstShow = 0, lastShow = 0, hole = 0;
    bool stuck() { return hdrStop && ten && !freshSurface && hdrOut >= hdrStop ? true : block && !healed && nowUs() - born > block; }
    const int64_t lead = getenv("ECRAN") ? atoll(getenv("ECRAN")) : 0; std::deque<std::pair<uint32_t, int64_t>> shown; std::vector<int64_t> waits;
    bool ten = false; void hdr10(const uint8_t* m) override { ten = m; }
    bool configure(int c, int w, int h, int) override { if (ten) { printf("  HDR10 demande%s\n", getenv("REFUS") ? ", refuse" : ""); if (getenv("REFUS")) return false; } printf("  decodeur : %s %dx%d\n", c ? "H.264" : "HEVC", w, h); if (slow) Sleep(DWORD(slow)); if (stuck() && ++opens >= heal) healed = true; q.clear(); keyed = false; held = 0; return true; }
    bool feed(uint32_t id, const Bytes& d, bool key) override { if (q.size() >= 6) return false; if (!keyed && !key) printf("  ERREUR : premiere image sans cle\n"); if (keyed && !key && id != last + 1) ordered = false; keyed = true; last = id; if (f) fwrite(d.data(), 1, d.size(), f); busy = std::max(busy, nowUs()) + 9000; q.push_back({id, busy + 5000}); return true; }
    bool output(uint32_t& id) override { if (stuck() || q.empty() || q.front().second > nowUs()) return false; id = q.front().first; q.pop_front(); hdrOut += ten; maxHeld = std::max(maxHeld, ++held); return true; }
    void show(uint32_t id, int64_t t) override { ++shows; --held; const int64_t n = nowUs(); if (!firstShow) firstShow = n; if (lastShow) hole = std::max(hole, n - lastShow); lastShow = n; at.push_back(t); if (!lead) return; const double p = 16683.35, r = std::ceil(double(t + lead) / p) * p; if (!shown.empty() && shown.back().second >= int64_t(r)) shown.pop_back(); shown.push_back({id, int64_t(r)}); waits.push_back(int64_t(r) - t - lead); }
    bool rendered(uint32_t& id, int64_t& t) override { if (shown.empty() || shown.front().second > nowUs()) return false; id = shown.front().first; t = shown.front().second; shown.pop_front(); return true; }
    void drop(uint32_t) override { --held; } bool failed() const override { return false; } void close() override { q.clear(); }
};
struct FakeAudio : AudioOut {
    const int out = getenv("SORTIE") ? atoi(getenv("SORTIE")) : 88;   // chemin du son simulé, ms ; SALVE=échantillons demandés d'un coup
    const int burst = getenv("SALVE") ? atoi(getenv("SALVE")) : 240;
    std::thread th; std::atomic<bool> run{false}; std::atomic<int64_t> frames{0}, stamp{0}; FILE* f = nullptr; int64_t quiet = 0, loud = 0;
    bool open(std::function<void(int16_t*, int)> r) override { close(); run = true; frames = 0; th = std::thread([this, r] { std::vector<int16_t> b(size_t(burst) * 2); int64_t t = nowUs(); timeBeginPeriod(1); while (run) { r(b.data(), burst); bool z = true; for (int16_t s : b) z &= s == 0; ++(z ? quiet : loud); if (f) fwrite(b.data(), 2, b.size(), f); stamp = t + out * 1000; frames += burst; t += burst * 1000000ll / 48000; while (nowUs() < t) Sleep(1); } }); return true; }
    bool timestamp(int64_t& fr, int64_t& us) override { if (!run || frames < burst) return false; fr = frames - burst; us = stamp; return true; }
    bool failed() const override { return false; } void close() override { run = false; if (th.joinable()) th.join(); }
    ~FakeAudio() override { close(); }
};
