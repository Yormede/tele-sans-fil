// Mêmes scénarios que LockedSyncTest.java, plus l'estimateur d'horloge et le mode rapide.
#include "../commun/horloge.hpp"
#include "../commun/synchro.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <new>
#include <random>
#include <vector>
using namespace tvson;

static long g_allocs = 0;
void* operator new(std::size_t n) { ++g_allocs; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static int ok = 0, ko = 0;
static void check(const char* name, bool c) { c ? ++ok : ++ko; std::printf("%s %s\n", c ? "OK   " : "ECHEC", name); }

struct World {
    Config cfg;
    double ppm = 0; int jitter = 0; int64_t realStart = 90, realDrain = 90;  // ms
    int64_t aFrom = -1, aTo = -1, vFrom = -1, vTo = -1; bool still = false;
    std::mt19937 rnd{7};
    double heard = 0, speed = 1, arrived = 0, maxErr = 0, lost = 0, resSum = 0; long resN = 0;
    double errAfterRestart = 0;
    long rendered = 0, pauses = 0, starts = 0, skips = 0, drops = 0, under = 0, pollAllocs = 0;
    int64_t startAt = INT64_MAX, stopAt = INT64_MAX; bool on = false;
    int64_t lastA = 0, lastV = 0, learned = 0; bool refused = false;
    struct Msg { int kind; int64_t a, b; };
    std::multimap<int64_t, Msg> net;
    // Faux moteur vidéo : décode après ShowAt, affiche à l'heure dite, attend une décision s'il est en retard.
    struct Img { int64_t cap, at, done; bool told; };
    std::map<uint64_t, Img> eng;
    int64_t aheadMs = 0; int64_t decodeMs = 8, slowFrom = -1, slowTo = -1, slowMs = 0; int64_t leadAt = -1, leadUs = 0; int64_t clockJumpAt = -1, clockJumpUs = 0;
    double minLead = 1e9; Counters k; int64_t gotLead = 0;

    int64_t arrival(int64_t t, int64_t from, int64_t to, int64_t& last) {
        int64_t at = t + 5 + (jitter ? int64_t(rnd() % unsigned(jitter + 1)) : 0);
        if (t >= from && t < to && at < to + 5) at = to + 5;
        if (at < last) at = last;
        return last = at;
    }
    void run(int64_t ms) {
        Synchronizer s(Mode::Locked, cfg); Step st; int64_t frame = 0; uint64_t id = 0;
        for (int64_t t = 0; t < ms; ++t) {
            if (t % 5 == 0) net.insert({arrival(t + 5, aFrom, aTo, lastA), {0, t * 1000, (t + 5) * 1000}});
            for (; frame * 1000 / 60 <= t; ++frame) net.insert({arrival(t, vFrom, vTo, lastV), {still && frame ? 2 : 1, frame * 1000000 / 60, 0}});
            while (!net.empty() && net.begin()->first <= t) {
                Msg m = net.begin()->second; net.erase(net.begin());
                if (m.kind == 0) { s.audioUntil(m.a, m.b); arrived = double(m.b); }
                else if (m.kind == 1) { if (!s.frameReady({id++, m.a, t * 1000})) { refused = true; s.videoUntil(m.a); } }
                else s.videoUntil(m.a);
            }
            if (t >= startAt) { on = true; startAt = INT64_MAX; }
            if (t >= stopAt) { on = false; stopAt = INT64_MAX; }
            if (on) { heard += 1000 * speed * (1 + ppm / 1e6); if (heard > arrived) ++under; }
            if (t == clockJumpAt) heard += double(clockJumpUs);
            if (on && t % 20 == 0) s.audioClock(int64_t(heard) + aheadMs * 1000, (t + aheadMs) * 1000);
            if (t == leadAt) gotLead = s.setDecodeLead(leadUs);
            for (auto& e : eng) if (!e.second.told && e.second.done <= t * 1000) { e.second.told = true; s.frameDecoded(e.first, e.second.done); }
            if (t % 5 == 0) {
                long before = g_allocs; s.poll(t * 1000, st); pollAllocs += g_allocs - before;
                if (st.pauseAudio) { ++pauses; stopAt = t + realDrain; }
                if (st.skip) { if (starts) lost += double(st.skipToUs) - heard; ++skips; heard = double(st.skipToUs); }
                if (st.setSpeed) speed = st.speed;
                if (st.startAudio) { ++starts; startAt = t + realStart; }
                for (int i = 0; i < st.count; ++i) {
                    const Decision& d = st.frames[i];
                    if (d.verdict == Verdict::Drop) { ++drops; eng.erase(d.id); }
                    else if (d.verdict == Verdict::Cancel) eng.erase(d.id);
                    else if (eng.count(d.id)) eng[d.id].at = d.atUs;
                    else {
                        const int64_t dec = t >= slowFrom && t < slowTo ? slowMs : decodeMs;
                        eng[d.id] = Img{d.captureUs, d.atUs, (t + dec) * 1000, false};
                        if (starts > 0) minLead = std::fmin(minLead, double(d.atUs - t * 1000));
                    }
                }
            }
            for (auto e = eng.begin(); e != eng.end();) {
                if (e->second.at > t * 1000 || !e->second.told || e->second.done > e->second.at) { ++e; continue; }
                const double err = std::fabs(double(e->second.cap + cfg.offsetUs) - heard); e = eng.erase(e);
                ++rendered; if (err > maxErr) maxErr = err; if (starts > 1 && err > errAfterRestart) errAfterRestart = err;
            }
            if (on && t > ms / 2) { resSum += arrived - heard; ++resN; }
        }
        learned = s.startLatencyUs(); k = s.counters();
    }
    void print() const {
        std::printf("      ecart max %.1f ms, images %ld, pauses %ld, departs %ld, sauts %ld, jetees %ld, son manquant %ld ms, reserve %.0f ms, allocations %ld, marge min %.0f ms, retards %d, annulees %d, reports %d, arrets decodage %d\n",
                    maxErr / 1000, rendered, pauses, starts, skips, drops, under, resSum / double(resN ? resN : 1) / 1000, pollAllocs, minLead / 1000, k.lateFrames, k.cancels, k.reschedules, k.decodeStalls);
    }
    bool good(double err = 20000) const { return maxErr < err && under == 0 && pollAllocs == 0; }
};

static void clocks() {
    struct Case { const char* name; int jitter; double ppm; double limit; };
    for (const Case& k : {Case{"horloge : reseau calme", 0, 0, 100}, Case{"horloge : gigue 60 ms", 60000, 0, 1500}, Case{"horloge : gigue 60 ms et derive 150 ppm", 60000, 150, 1500}}) {
        ClockEstimator e; std::mt19937 r(3); double worst = 0; const int64_t off = 987654321;
        auto lag = [&] { if (!k.jitter) return int64_t(1000); double u = double(r() % 10000) / 10000; return int64_t(1000 + 300 * u + (r() % 4 == 0 ? k.jitter * u : 0)); };
        auto remote = [&](int64_t l) { return l + off + int64_t(double(l) * k.ppm / 1e6); };
        for (int64_t t = 0; t < 600000000; t += 250000) {
            int64_t a = lag(), b = lag();
            e.exchange(t, remote(t + a), remote(t + a + 50), t + a + 50 + b);
            if (t > 30000000) worst = std::fmax(worst, std::fabs(double(e.toRemote(t + 100000) - remote(t + 100000))));
        }
        const int64_t back = e.toLocal(e.toRemote(600000000)) - 600000000;
        check(k.name, worst < k.limit && std::llabs(back) <= 2);
        std::printf("      erreur max %.3f ms\n", worst / 1000);
    }
    ClockEstimator e; check("horloge : echange incoherent refuse", !e.exchange(100, 50, 40, 90) && !e.ready());
}

int main() {
    { World w; w.run(20000); check("regime normal", w.good() && !w.pauses && !w.drops && w.rendered > 1100); w.print(); }
    { World w; w.jitter = 60; w.run(30000); check("gigue 60 ms", w.good() && !w.pauses); w.print(); }
    { World w; w.aFrom = 5000; w.aTo = 5600; w.run(15000); check("coupure du son 600 ms", w.good() && w.pauses == 1 && w.starts == 2 && w.lost == 0); w.print(); }
    { World w; w.vFrom = 5000; w.vTo = 5600; w.run(15000); check("coupure de l'image 600 ms", w.good() && w.pauses == 1 && w.starts == 2 && w.lost == 0); w.print(); }
    { World w; w.vFrom = 5000; w.vTo = 8000; w.run(20000); check("coupure de 3 s : saut commun", w.good() && w.pauses == 1 && w.skips == 2 && w.lost > 0); w.print(); }
    { World w; w.cfg.maxUs = INT64_MAX; w.aFrom = 5000; w.aTo = 5600; w.run(20000); check("saut interdit : aucun son perdu", w.good() && w.skips == 1 && w.lost == 0); w.print(); }
    for (double p : {200.0, -200.0}) { World w; w.ppm = p; w.run(1800000); check(p > 0 ? "derive +200 ppm, 30 min" : "derive -200 ppm, 30 min", w.good() && !w.pauses && std::fabs(w.resSum / double(w.resN) - 250000) < 60000); w.print(); }
    { World w; w.still = true; w.run(10000); check("bureau immobile", w.good() && !w.pauses && w.rendered == 1); w.print(); }
    for (int64_t o : {60000, -60000}) { World w; w.cfg.offsetUs = o; w.run(20000); check(o > 0 ? "reglage fin +60 ms" : "reglage fin -60 ms", w.good() && !w.pauses); w.print(); }
    { World w; w.realStart = 150; w.aFrom = 5000; w.aTo = 5600; w.run(15000);
      check("delai de depart mal estime : appris pour la reprise", w.good(80000) && w.starts == 2 && w.errAfterRestart < 20000); w.print(); std::printf("      apres reprise %.1f ms, delai appris %.0f ms\n", w.errAfterRestart / 1000, double(w.learned) / 1000); }
    { World w; w.aheadMs = 85; w.run(20000); check("horloge du son en avance de 85 ms", w.good() && w.pauses == 0); w.print(); }
    { World w; w.aheadMs = 85; w.aFrom = 5000; w.aTo = 5600; w.run(15000); check("meme horloge, son coupe 600 ms : arret commun", w.good() && w.pauses == 1 && w.starts == 2); w.print(); }
    { World w; w.aheadMs = 85; w.vFrom = 5000; w.vTo = 5600; w.run(15000); check("meme horloge, image coupee 600 ms : arret commun", w.good() && w.pauses == 1 && w.starts == 2); w.print(); }
    { World w; w.run(20000); check("marge respectee : decodage + une periode", w.good() && w.minLead >= 12000 + 16667 && w.k.lateFrames == 0); w.print(); }
    { World w; w.cfg.decodeLeadUs = 60000; w.decodeMs = 55; w.cfg.drainUs = 20000; w.realDrain = 20; w.aFrom = 5000; w.aTo = 5600; w.run(15000);
      check("son coupe pendant le decodage : images annulees puis reprises", w.good() && w.pauses == 1 && w.k.cancels > 0 && w.drops == 0 && w.lost == 0 && w.rendered > 840); w.print(); }
    { World w; w.slowFrom = 5000; w.slowTo = 5200; w.slowMs = 60; w.run(15000);
      check("decodage en retard de 60 ms : ecart borne, signale, sans arret", w.good(60000) && w.k.lateFrames > 0 && w.pauses == 0); w.print(); }
    { World w; w.slowFrom = 5000; w.slowTo = 5040; w.slowMs = 700; w.run(15000);
      check("decodage bloque 700 ms : son et image s'arretent ensemble", w.under == 0 && w.k.decodeStalls >= 1 && w.starts >= 2 && w.lost == 0); w.print(); }
    { World w; w.decodeMs = 8; w.leadAt = 5000; w.leadUs = 40000; w.slowFrom = 5100; w.slowTo = 99999; w.slowMs = 38; w.run(15000);
      check("marge augmentee en cours de lecture", w.good() && w.gotLead == 40000 && w.k.lateFrames == 0 && w.pauses == 0); w.print(); }
    { World w; w.cfg.decodeLeadUs = 40000; w.leadAt = 5000; w.leadUs = 10000; w.run(15000); check("marge reduite en cours de lecture", w.good() && w.k.lateFrames == 0 && w.pauses == 0 && w.drops == 0); w.print(); }
    { Synchronizer s; check("marge excessive bornee", s.setDecodeLead(900000) == 120000 - 16667 - 5000); }
    { World w; w.cfg.decodeLeadUs = 60000; w.clockJumpAt = 5003; w.clockJumpUs = 45000; w.run(15000);
      check("saut de l'horloge du son : images programmees reportees", w.good(50000) && w.k.reschedules > 0 && w.pauses == 0); w.print(); }
    { World w; w.cfg.startLatencyUs = 10000; w.realStart = 10; w.run(15000); check("sortie audio tres rapide : depart attend le decodage", w.good() && w.k.lateFrames == 0); w.print(); }
    { Config c; c.lowWaterUs = 10000; check("reglage incoherent refuse", Synchronizer(Mode::Locked, c).configRejected()); }
    { Synchronizer s(Mode::Fast); Step st; for (uint64_t i = 0; i < 3; ++i) s.frameReady({i, int64_t(i) * 16667, 0}); s.poll(777, st);
      check("mode rapide : derniere image tout de suite", st.count == 3 && st.frames[0].verdict == Verdict::Drop && st.frames[1].verdict == Verdict::Drop && st.frames[2].verdict == Verdict::ShowAt && st.frames[2].id == 2 && st.frames[2].atUs == 777); }
    { Synchronizer s; bool all = true; for (uint64_t i = 0; i < 64; ++i) all = all && s.frameReady({i, int64_t(i), 0}); check("file pleine signalee", all && !s.frameReady({64, 64, 0})); }
    { World w; w.cfg.fresh = true; w.aFrom = 5000; w.aTo = 5600; w.run(20000); check("reprise fraiche : pas de retard garde", w.good() && w.pauses == 1 && w.starts == 2 && std::fabs(w.resSum / double(w.resN) - 250000) < 25000); w.print(); }
    { World w; w.cfg.fresh = true; w.cfg.speedGain = 0.15e-6; w.jitter = 60; w.run(60000); check("correction rapide avec gigue 60 ms", w.good() && !w.pauses); w.print(); }
    { Synchronizer s; Step st; s.frameReady({7, 0, 0}); int shown = 0, dropped = 0; for (int64_t t = 0; t < 2000000; t += 5000) { s.audioUntil(900000, 900000 + t); s.videoUntil(900000 + t); s.poll(t, st); for (int i = 0; i < st.count; ++i) (st.frames[i].verdict == Verdict::ShowAt ? shown : dropped)++; if (st.count) s.frameDecoded(7, t); }
      check("image immobile plus ancienne que le depart : affichee", shown >= 1 && dropped == 0); }
    clocks();
    std::printf("%d reussis, %d echoues\n", ok, ko);
    return ko != 0;
}
