#include "../commun/debit.hpp"
#include <cstdio>
#include <cstdlib>
using tvson::RateControl;
static void check(bool b, const char* n) { std::printf("%s %s\n", b ? "ok  " : "RATÉ", n); if (!b) std::exit(1); }
int main() {
    const int64_t S = 1000000; RateControl r; int64_t t = 100 * S; RateControl::Sample ok{0, 2.5, 2.2, 1.0};
    auto run = [&](RateControl::Sample s, double sec) { for (int i = 0; i < int(sec * 2); ++i) { t += S / 2; r.update(s, t); } };
    r.begin(60000, 60000, true, t); check(r.kbps() == 24000, "départ à 40 %"); run(ok, 9); check(r.kbps() == 60000, "débit de base atteint"); run(ok, 120); check(r.kbps() == 60000, "sans option, jamais au-dessus de 60");
    r.begin(60000, 100000, true, t); run(ok, 9); check(r.kbps() == 60000, "option : 60 d'abord"); run(ok, 25); check(r.kbps() == 100000, "option : 100 après 30 s calmes");
    auto weak = [&](RateControl::Sample s, const char* n) { r.begin(60000, 100000, true, t); run(ok, 40); check(r.kbps() == 100000, "à 100"); t += S / 2; r.update(s, t); check(r.kbps() == 60000, n); };
    weak({0.006, 2.5, 2.2, 1.6}, "pertes : retour à 60 en un relevé"); weak({0, 15, 2.2, 1.6}, "aller-retour en hausse : retour à 60"); weak({0, 2.5, 16, 1.6}, "images qui s'étalent : retour à 60"); weak({0.1, 80, 30, 1.6}, "gros trou : retour à 60"); t += S / 2; r.update({0.1, 80, 30, 1}, t); check(r.kbps() == 45000, "le trou dure : 45");
    r.begin(60000, 100000, true, t); run(ok, 40); int top = 0; for (int i = 0; i < 1200; ++i) { t += S / 2; const int k = r.update(r.kbps() > 85000 ? RateControl::Sample{0.01, 2.5, 2.2, 1.5} : ok, t); top += k > 60000; } check(r.falls() <= 6, "Wi-Fi limité : les essais s'espacent"); std::printf("     %d retours en 10 min, %d %% du temps au-dessus de 60\n", r.falls(), top / 12);
    r.begin(60000, 100000, true, t); run(ok, 40); run({0.004, 2, 2, 1}, 5); check(r.kbps() == 60000, "petites pertes à 60 : on reste à 60");
}
