// Écran et haut-parleur simulés : décodage 14 ms, sortie son 88 ms.
#pragma once
#include "../pc/com.hpp"
#include "../commun/recepteur.hpp"
#include <cstdio>
#include <thread>
using namespace tvson;
struct FakeDecoder : VideoDecoder {
    std::deque<std::pair<uint32_t, int64_t>> q; int shows = 0; uint32_t last = 0; bool ordered = true, keyed = false; std::map<uint32_t, int64_t> cap; std::vector<int64_t> at; FILE* f = nullptr; int held = 0, maxHeld = 0; int64_t busy = 0;
    bool configure(int c, int w, int h, int) override { printf("  decodeur : %s %dx%d\n", c ? "H.264" : "HEVC", w, h); q.clear(); keyed = false; held = 0; return true; }
    bool feed(uint32_t id, const Bytes& d, bool key) override { if (q.size() >= 6) return false; if (!keyed && !key) printf("  ERREUR : premiere image sans cle\n"); if (keyed && !key && id != last + 1) ordered = false; keyed = true; last = id; if (f) fwrite(d.data(), 1, d.size(), f); busy = std::max(busy, nowUs()) + 9000; q.push_back({id, busy + 5000}); return true; }
    bool output(uint32_t& id) override { if (q.empty() || q.front().second > nowUs()) return false; id = q.front().first; q.pop_front(); maxHeld = std::max(maxHeld, ++held); return true; }
    void show(uint32_t, int64_t t) override { ++shows; --held; at.push_back(t); } void drop(uint32_t) override { --held; } bool failed() const override { return false; } void close() override { q.clear(); }
};
struct FakeAudio : AudioOut {
    std::thread th; std::atomic<bool> run{false}; std::atomic<int64_t> frames{0}, stamp{0}; FILE* f = nullptr; int64_t quiet = 0, loud = 0;
    bool open(std::function<void(int16_t*, int)> r) override { close(); run = true; frames = 0; th = std::thread([this, r] { int16_t b[480]; int64_t t = nowUs(); timeBeginPeriod(1); while (run) { r(b, 240); bool z = true; for (int16_t s : b) z &= s == 0; ++(z ? quiet : loud); if (f) fwrite(b, 2, 480, f); stamp = t + 88000; frames += 240; t += 5000; while (nowUs() < t) Sleep(1); } }); return true; }
    bool timestamp(int64_t& fr, int64_t& us) override { if (!run || frames < 240) return false; fr = frames - 240; us = stamp; return true; }
    bool failed() const override { return false; } void close() override { run = false; if (th.joinable()) th.join(); }
    ~FakeAudio() override { close(); }
};
