// Calage de l'envoi sur l'affichage de la télé, en mode rapide. Une image prête juste après la relève attend
// presque une période entière pour rien : la télé mesure cette attente et dit au PC de combien décaler l'envoi.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace tvson {
class PhaseLock {
public:
    static constexpr int64_t kMarginUs = 2500, kStepUs = 2000;
    // doneUs : image décodée et remise à l'écran ; shownUs : heure d'affichage annoncée par le système.
    void add(int64_t doneUs, int64_t shownUs) {
        const int64_t d = shownUs - doneUs; if (d < 0 || d > 200000) return;
        if (first_ && (shownUs <= last_ || shownUs - last_ > 500000)) first_ = 0;   // écran resté immobile : la période se remesure
        if (!first_) first_ = shownUs;
        last_ = shownUs; if (last_ - first_ > 2000000) { const int64_t n = int64_t(double(last_ - first_) / (period_ > 0 ? period_ : 16667) + .5); period_ = double(last_ - first_) / double(n); } if (last_ - first_ > 20000000) first_ = 0;
        wait_.push_back(d); low_.push_back(d); std::sort(low_.begin(), low_.end()); if (low_.size() > 3) low_.pop_back();
    }
    double periodUs() const { return period_; }           // 0 : pas encore connue
    bool locked() const { return learned_ >= kLearn; }
    int64_t floorUs() const { return low_.empty() ? 0 : low_.back(); }   // délai incompressible du système (3e plus petit vu)
    // À appeler deux fois par seconde. Rend le décalage à appliquer : positif, envoyer plus tard.
    int64_t shift() {
        if (wait_.size() < 12) return 0;
        const double t = period_ > 0 ? period_ : 16667; std::vector<double> x; int late = 0;
        for (int64_t w : wait_) { const double e = double(w - floorUs()); late += e > t * 1.1; x.push_back(e < 0 ? 0 : e - t * int64_t(e / t)); }
        const size_t n = x.size(); wait_.clear();
        if (!locked()) { ++learned_; return kStepUs; }      // balayer une période pour trouver la limite de relève
        bad_ = size_t(late) * 2 > n ? bad_ + 1 : 0;
        if (bad_ >= 6) { bad_ = learned_ = 0; low_.clear(); return 0; }   // la limite a changé : la rechercher
        // Les attentes forment un cercle d'une période : la plus petite est celle qui suit le plus grand vide.
        std::sort(x.begin(), x.end()); size_t at = 0; double gap = x[0] + t - x[n - 1];
        for (size_t i = 1; i < n; ++i) if (x[i] - x[i - 1] > gap) { gap = x[i] - x[i - 1]; at = i; }
        double s = x[(at + n / 20) % n] - double(kMarginUs); if (s > t / 2) s -= t;
        s *= s < 0 ? 0.7 : 0.35;                            // s'éloigner vite de la limite, s'en rapprocher doucement
        return int64_t(std::max(-4000.0, std::min(2000.0, s)));
    }
private:
    static constexpr int kLearn = 10;
    std::vector<int64_t> wait_, low_; int64_t first_ = 0, last_ = 0; double period_ = 0; int learned_ = 0, bad_ = 0;
};
}  // namespace tvson
