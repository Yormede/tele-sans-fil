// Choix du débit vidéo. Sous le débit de base : baisse sur pertes, remontée douce. Au-dessus (option) : montée
// prudente jusqu'au plafond, et retour immédiat au débit de base au premier signe de faiblesse du Wi-Fi.
#pragma once
#include <algorithm>
#include <cstdint>

namespace tvson {
class RateControl {
public:
    struct Sample { double loss = 0; double rttMs = 0, fillMs = 0, frameMbit = 0; };   // fillMs : du premier au dernier paquet d'une image, vu par la télé (0 : inconnu)
    void begin(int baseKbps, int topKbps, bool ramp, int64_t t) { base_ = baseKbps; top_ = std::max(baseKbps, topKbps); ramp_ = ramp; k_ = ramp ? std::max(6000, base_ * 2 / 5) : base_; bad_ = 0; drop_ = 0; rise_ = calm_ = start_ = t; hold_ = kHold; falls_ = 0; }
    void started(int64_t t) { start_ = calm_ = t; }   // la télé vient d'ouvrir son décodeur
    int kbps() const { return k_; }
    int falls() const { return falls_; }              // retours forcés au débit de base
    int update(const Sample& s, int64_t t) {
        const bool bad = s.loss > 0.03 || s.rttMs > 60;
        // Une image part étalée à 500 Mbit/s : bien plus long à l'arrivée, c'est une file d'attente qui se forme.
        const bool weak = bad || s.loss > 0.003 || s.rttMs > 12 || (s.fillMs > 0 && s.frameMbit > 0 && s.fillMs > s.frameMbit * 2 * 3 + 5);
        if (weak) calm_ = t;
        if (k_ > base_) {
            if (weak) { k_ = base_; ++falls_; hold_ = std::min(hold_ * 2, kHoldMax); rise_ = t; if (bad) bad_ = 1; }
            else if (t - rise_ >= 2000000 && k_ < top_) { k_ = std::min(top_, k_ + 10000); rise_ = t; }
            else if (k_ == top_ && t - rise_ > 300000000) { hold_ = kHold; }
            return k_;
        }
        bad_ = bad ? bad_ + 1 : 0;
        if (bad_ >= 2 && t - drop_ > 1000000) { k_ = std::max(6000, k_ * 3 / 4); drop_ = t; bad_ = 0; }
        else if (!bad && t - drop_ > 5000000 && t - rise_ > 1000000 && k_ < base_) { k_ = std::min(base_, k_ * 27 / 25); rise_ = t; }
        if (ramp_ && t - start_ > 1500000 && t - start_ < 8000000 && !bad && k_ < base_) k_ = std::min(base_, k_ * 23 / 20);   // départ : +15 % toutes les 0,5 s tant que tout passe
        if (k_ == base_ && top_ > base_ && t - calm_ > hold_ && t - rise_ > hold_) { k_ = std::min(top_, base_ + 10000); rise_ = t; }
        return k_;
    }
private:
    static constexpr int64_t kHold = 10000000, kHoldMax = 320000000;
    int base_ = 60000, top_ = 60000, k_ = 60000, bad_ = 0, falls_ = 0; bool ramp_ = true; int64_t drop_ = 0, rise_ = 0, start_ = 0, calm_ = 0, hold_ = kHold;
};
}  // namespace tvson
