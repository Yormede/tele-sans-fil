// Simule PC, réseau et télé pour vérifier PhaseLock : test_phase
#include "../commun/phase.hpp"
#include <cmath>
#include <cstdio>
#include <random>
int main() {
    int bad = 0;
    for (double tv : {16666.7, 16683.3}) for (double sigma : {300., 1200., 2500.}) for (int seed = 0; seed < 20; ++seed) {
        std::mt19937 g{unsigned(seed)}; std::normal_distribution<double> n(0, sigma); std::uniform_real_distribution<double> u(0, 1); tvson::PhaseLock p;
        const double phi = u(g) * tv, base = 15700, chain = 15000; double due = u(g) * 16667, period = 1e6 / 60, sum = 0; int cnt = 0, late = 0; double lastShown = 0;
        for (int i = 0; i < 3600; ++i, due += period) {
            const double done = due + chain + std::fabs(n(g)) + (u(g) < 0.01 ? 8000 : 0); double shown = phi + std::ceil((done + base - phi) / tv) * tv; const bool same = shown <= lastShown + 1; lastShown = std::max(lastShown, shown);   // deux images dans la même période : la plus récente gagne
            if (!same) p.add(int64_t(done), int64_t(shown + 100 * (u(g) - .5)));
            if (i % 30 == 29) { due += double(p.shift()); if (p.periodUs() > 0) period = p.periodUs(); }
            if (i > 1200) { const double w = shown - done - base; sum += w; ++cnt; late += w > tv * 0.8 || w > tv; }
        }
        const double m = sum / cnt; const bool ok = m < 3200 + double(tvson::PhaseLock::kMarginUs) + 1.3 * sigma && late < cnt * (sigma > 2000 ? .12 : .06) && std::fabs(p.periodUs() - tv) < 3; bad += !ok;
        if (!seed || !ok) printf("tele %.1f us, gigue %.0f us : attente moyenne %.2f ms (sans calage %.2f), images juste manquees %.1f %%, periode %.1f %s\n", tv, sigma, m / 1000, tv / 2000, 100. * late / cnt, p.periodUs(), ok ? "" : "ECHEC");
    }
    printf(bad ? "%d echecs\n" : "calage : tout passe\n", bad); return bad != 0;
}
