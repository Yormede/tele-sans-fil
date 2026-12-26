// Verrouillage de l'image sur l'horloge du son. C++17, aucune dépendance, aucune allocation, aucun verrou.
//
// Fil d'exécution : une instance = un fil (celui du rendu). Le rappel audio temps réel n'appelle
// jamais cette classe : il échange avec elle par des atomiques (voir la partie son).
//
// Horloges : « capture » = horloge monotone de l'émetteur, commune au son et à l'image.
//            « local »   = horloge monotone de la télé, passée en paramètre (jamais lue ici).
// L'image et le son se comparent uniquement en temps de capture : l'estimateur d'écart n'est pas
// nécessaire au verrouillage, seulement pour mesurer la latence totale.
//
// L'émetteur doit envoyer du silence quand le PC se tait et répéter l'heure (videoUntil) quand l'image
// est immobile (drapeau IMAGE_REPETEE du flux vidéo), sinon un bureau immobile ressemblerait à une coupure.
//
// Mode verrouillé, contrat du moteur vidéo :
//   frameReady    dès que l'image COMPRESSÉE est complète. La garder jusqu'à Drop ou jusqu'à l'affichage.
//   ShowAt        décoder maintenant, afficher à atUs. Reçu au moins decodeLead + une période d'écran avant,
//                 sauf reprise après retard. Un second ShowAt pour la même image remplace l'heure (report).
//   Cancel        ne pas afficher ; garder l'image compressée. Un nouveau ShowAt suivra, ou un Drop.
//   Drop          libérer l'image, jamais affichée ensuite.
//   frameDecoded  à la fin du décodage, une fois par ShowAt initial (de nouveau après un Cancel).
//   Une image non décodée à son heure n'est PAS affichée d'office : le moteur attend la décision suivante.
#pragma once
#include <cstdint>

namespace tvson {

enum class Mode { Fast, Locked };
enum class State { Waiting, Buffering, Playing };
enum class Verdict { ShowAt, Drop, Cancel };

struct FrameReady { uint64_t id; int64_t captureUs; int64_t readyUs; };
struct Decision { Verdict verdict; uint64_t id; int64_t captureUs; int64_t atUs; };

struct Config {
    int64_t targetUs = 250000;        // réserve avant de démarrer ou de reprendre
    int64_t lowWaterUs = 120000;      // sous ce seuil, son et image s'arrêtent
    int64_t maxUs = 1000000;          // au-delà, à la reprise, saut commun (INT64_MAX : jamais)
    int64_t drainUs = 90000;          // son encore entendu après une demande de pause
    int64_t startLatencyUs = 90000;   // entre la demande de départ et le premier son entendu
    int64_t decodeLeadUs = 12000;     // durée de décodage à prévoir, modifiable à chaud
    int64_t periodUs = 16667;         // période de l'écran
    int64_t pollUs = 5000;            // intervalle maximal entre deux poll
    int64_t rescheduleUs = 3000;      // écart à partir duquel une heure déjà donnée est corrigée
    int64_t decodeStallUs = 100000;   // décodage en retard de plus : arrêt commun du son et de l'image
    int64_t offsetUs = 0;             // réglage fin : positif = image plus tardive
    double maxSpeedDelta = 0.005;     // correction de vitesse contre la dérive
    double speedGain = 0.05e-6;       // correction par µs d'écart avec la réserve voulue
    bool fresh = false;               // au départ et à la reprise, sauter ce qui s'est accumulé en trop
    bool valid() const {
        return lowWaterUs >= drainUs && drainUs >= 0 && targetUs > lowWaterUs && maxUs >= targetUs && startLatencyUs >= 0
            && decodeLeadUs >= 0 && periodUs > 0 && pollUs >= 0 && rescheduleUs > 0 && decodeStallUs > 0
            && decodeLeadUs + periodUs + pollUs <= lowWaterUs && maxSpeedDelta >= 0 && maxSpeedDelta <= 0.02;
    }
};

// Résultat d'un passage. Appliquer dans l'ordre : pause, saut, vitesse, départ, images.
struct Step {
    static constexpr int kMax = 128;
    bool pauseAudio = false, skip = false, setSpeed = false, startAudio = false;
    int64_t skipToUs = 0;             // jeter le son plus ancien que ce point
    double speed = 1.0;
    Decision frames[kMax];
    int count = 0;                    // toute image absente de la liste garde sa dernière décision
};

struct Counters { int64_t lastAudio = 0, lastVideo = 0, lastLow = 0;   /* avance du son et de l'image au dernier arrêt, et seuil */ int stalls = 0, decodeStalls = 0, lateFrames = 0, cancels = 0, reschedules = 0; };

class Synchronizer {
public:
    static constexpr int kFrames = 64;   // images détenues, programmées ou non

    explicit Synchronizer(Mode mode = Mode::Locked, const Config& c = Config()) : c_(c), mode_(mode) {
        if (!c_.valid()) { c_ = Config(); configRejected_ = true; }
        startLatency_ = c_.startLatencyUs;
    }
    bool configRejected() const { return configRejected_; }

    // false : file pleine, l'image n'est pas prise et l'appelant doit la libérer.
    bool frameReady(const FrameReady& f) {
        videoUntil(f.captureUs);
        if (n_ + m_ >= kFrames) { refused_ = f.captureUs; return false; }
        insert(f);
        return true;
    }
    void frameDecoded(uint64_t id, int64_t endUs) {
        for (int i = 0; i < m_; ++i) if (out_[i].f.id == id && !out_[i].decoded) { out_[i].decoded = true; out_[i].endUs = endUs; return; }
    }
    void videoUntil(int64_t us) {
        if (videoFirst_ == kNone) videoFirst_ = us;
        if (us > videoEnd_) videoEnd_ = us;
    }
    // Son reçu sans trou de startUs à endUs.
    void audioUntil(int64_t startUs, int64_t endUs) {
        if (audioFirst_ == kNone) audioFirst_ = startUs;
        if (endUs > audioEnd_) audioEnd_ = endUs;
    }
    // Mesure réelle : le son captureUs est entendu à l'heure localUs (AAudioStream_getTimestamp).
    void audioClock(int64_t captureUs, int64_t localUs) {
        if (state_ != State::Playing || armed_ || localUs < startLocal_) return;
        const int64_t p = positionUs(localUs), error = captureUs - p;
        if (!learned_) {               // le délai de départ réel sert pour la prochaine reprise
            learned_ = true;
            startLatency_ = clamp(startLatency_ - error, 0, 500000);
        }
        anchorPts_ = p + ((error > kJumpUs || error < -kJumpUs) ? error : error / 8);
        anchorLocal_ = localUs;
    }
    // Marge de décodage, à chaud. Renvoie la valeur retenue : elle est bornée pour tenir sous lowWaterUs.
    // Les images déjà programmées gardent leur heure ; la nouvelle marge vaut pour les suivantes.
    int64_t setDecodeLead(int64_t us) { return c_.decodeLeadUs = clamp(us, 0, c_.lowWaterUs - c_.periodUs - c_.pollUs); }

    // Réserve, à chaud : lowUs est le son déjà parti vers le haut-parleur (rien ne sert de descendre dessous).
    void setReserve(int64_t targetUs, int64_t lowUs) {
        c_.drainUs = clamp(lowUs, 0, 400000); c_.lowWaterUs = clamp(lowUs, c_.decodeLeadUs + c_.periodUs + c_.pollUs, 400000);
        c_.targetUs = clamp(targetUs, c_.lowWaterUs + 8000, 900000); if (c_.maxUs < c_.targetUs) c_.maxUs = c_.targetUs;
    }
    // Avance de ce qui est reçu sur ce qui est entendu ; négatif hors lecture.
    int64_t reserveUs(int64_t nowUs) const { return state_ == State::Playing && !armed_ && nowUs >= startLocal_ ? reserve(positionUs(nowUs)) : -1; }

    State state() const { return state_; }
    const Counters& counters() const { return k_; }
    int held() const { return n_ + m_; }
    int64_t startLatencyUs() const { return startLatency_; }
    int64_t positionUs(int64_t nowUs) const {
        // Le repère peut être dans le futur (son remis à la sortie, pas encore entendu) : on remonte alors le temps.
        const int64_t dt = (nowUs > startLocal_ ? nowUs : startLocal_) - anchorLocal_;
        const int64_t p = anchorPts_ + int64_t(double(dt) * speed_);
        return p < frozen_ ? p : frozen_;
    }

    void poll(int64_t nowUs, Step& s) {
        s = Step();
        if (mode_ == Mode::Fast) { fast(nowUs, s); return; }
        if (state_ == State::Waiting) {
            if (audioFirst_ == kNone || videoFirst_ == kNone) return;
            const int64_t v = videoFirst_ + c_.offsetUs;
            skipTo(audioFirst_ > v ? audioFirst_ : v, nowUs, s);
            state_ = State::Buffering;
        }
        if (state_ == State::Playing) {
            const bool stuck = overdueBy(nowUs) > c_.decodeStallUs;
            const int64_t r = reserve(positionUs(nowUs));
            // Tant que le départ n'a pas eu lieu, la réserve se remplit encore.
            if (stuck || (nowUs >= startLocal_ && r < c_.lowWaterUs)) { if (stuck) ++k_.decodeStalls; pause(nowUs, s); }
            else if (nowUs >= startLocal_) adjust(r, nowUs, s);
        }
        finish(nowUs, s);
        program(nowUs, s);
        if (state_ == State::Buffering && positionUs(nowUs) >= frozen_ && overdueBy(nowUs) < 0) tryStart(nowUs, s);
        if (armed_ && nowUs >= anchorLocal_ - startLatency_) { armed_ = false; s.startAudio = true; }
        lastPoll_ = nowUs;
    }

private:
    static constexpr int64_t kNone = INT64_MIN, kLateUs = 25000, kJumpUs = 40000;
    struct Out { FrameReady f; int64_t at; int64_t endUs; bool decoded; };
    static int64_t clamp(int64_t v, int64_t lo, int64_t hi) { return v < lo ? lo : v > hi ? hi : v; }

    void insert(const FrameReady& f) {
        int i = n_++;
        for (; i > 0 && q_[i - 1].captureUs > f.captureUs; --i) q_[i] = q_[i - 1];
        q_[i] = f;
    }
    void say(Step& s, Verdict v, const FrameReady& f, int64_t at) { if (s.count < Step::kMax) s.frames[s.count++] = Decision{v, f.id, f.captureUs, at}; }
    FrameReady pop() { const FrameReady f = q_[0]; for (int i = 1; i < n_; ++i) q_[i - 1] = q_[i]; --n_; return f; }
    void removeOut(int k) { for (int i = k + 1; i < m_; ++i) out_[i - 1] = out_[i]; --m_; }

    void fast(int64_t nowUs, Step& s) {
        while (n_ > 1) say(s, Verdict::Drop, pop(), nowUs);
        if (n_ == 1) say(s, Verdict::ShowAt, pop(), nowUs);
    }
    int64_t reserve(int64_t p) const {
        const int64_t a = audioEnd_ - p, v = videoEnd_ + c_.offsetUs - p;
        return a < v ? a : v;
    }
    int64_t dueOf(const FrameReady& f) const { const int64_t d = f.captureUs + c_.offsetUs; return d > floor_ ? d : floor_; }
    int64_t localOf(int64_t due) const { return anchorLocal_ + int64_t(double(due - anchorPts_) / speed_); }
    // Retard de la plus ancienne image programmée et non décodée ; négatif s'il n'y en a pas.
    int64_t overdueBy(int64_t nowUs) const {
        int64_t w = -1;
        for (int i = 0; i < m_; ++i) if (!out_[i].decoded && nowUs - out_[i].at > w) w = nowUs - out_[i].at;
        return w;
    }

    void skipTo(int64_t pts, int64_t nowUs, Step& s) {
        anchorPts_ = floor_ = frozen_ = pts;
        anchorLocal_ = startLocal_ = nowUs;
        s.skip = true;
        s.skipToUs = pts;
    }
    void pause(int64_t nowUs, Step& s) {
        // Départ encore en attente : aucun son n'est parti, la position ne bouge plus.
        k_.lastAudio = audioEnd_ - positionUs(nowUs); k_.lastVideo = videoEnd_ + c_.offsetUs - positionUs(nowUs); k_.lastLow = c_.lowWaterUs;
        frozen_ = armed_ ? anchorPts_ : positionUs(nowUs) + (nowUs < startLocal_ ? 0 : c_.drainUs);
        s.pauseAudio = !armed_;
        armed_ = false;
        state_ = State::Buffering;
        ++k_.stalls;
        for (int i = m_ - 1; i >= 0; --i) if (dueOf(out_[i].f) > frozen_ && out_[i].at > nowUs) {
            say(s, Verdict::Cancel, out_[i].f, nowUs);
            insert(out_[i].f);
            removeOut(i);
            ++k_.cancels;
        }
    }
    void tryStart(int64_t nowUs, Step& s) {
        const int64_t r = reserve(frozen_);
        // Le départ attend au besoin que la première image ait le temps d'être décodée.
        // La réserve grossit pendant cette attente : on en tient compte pour ne pas ajouter de retard.
        const int64_t need = c_.decodeLeadUs + c_.periodUs, wait = startLatency_ > need ? startLatency_ : need;
        const int64_t enough = c_.targetUs > wait ? c_.targetUs - wait : 0;
        if (r < enough || r <= 0) return;
        if (r > c_.maxUs || (c_.fresh && r > enough + 10000)) skipTo(frozen_ + r - enough, nowUs, s);
        anchorPts_ = frozen_;
        anchorLocal_ = startLocal_ = nowUs + wait;
        frozen_ = INT64_MAX;
        speed_ = 1.0;
        filtered_ = double(reserve(anchorPts_) + wait);
        learned_ = false;
        armed_ = true;
        state_ = State::Playing;
        s.setSpeed = true;
        s.speed = 1.0;
        program(nowUs, s);
    }
    void adjust(int64_t r, int64_t nowUs, Step& s) {
        const double dt = lastPoll_ == kNone ? 0 : double(nowUs - lastPoll_) / 2e6;
        filtered_ += (double(r) - filtered_) * (dt < 1 ? dt : 1);
        double d = (filtered_ - double(c_.targetUs)) * c_.speedGain;
        if (d > c_.maxSpeedDelta) d = c_.maxSpeedDelta;
        if (d < -c_.maxSpeedDelta) d = -c_.maxSpeedDelta;
        const double diff = 1 + d - speed_;
        if (diff < 0.0002 && diff > -0.0002) return;
        anchorPts_ = positionUs(nowUs);
        anchorLocal_ = nowUs;
        speed_ = 1 + d;
        s.setSpeed = true;
        s.speed = speed_;
    }
    // Images déjà programmées : affichées, en retard, ou à reprogrammer.
    void finish(int64_t nowUs, Step& s) {
        for (int i = 0; i < m_;) {
            Out& o = out_[i];
            if (o.decoded && o.endUs > o.at) {          // décodage fini après l'heure prévue
                ++k_.lateFrames;
                bool newer = n_ > 0 && dueOf(q_[0]) <= positionUs(nowUs);
                for (int j = 0; j < m_; ++j) if (j != i && out_[j].f.captureUs > o.f.captureUs && out_[j].at <= nowUs) newer = true;
                say(s, newer ? Verdict::Drop : Verdict::ShowAt, o.f, nowUs);
                removeOut(i);
                continue;
            }
            if (o.at <= nowUs) { if (o.decoded) removeOut(i); else ++i; continue; }
            const int64_t want = localOf(dueOf(o.f));
            if (state_ == State::Playing && (want - o.at > c_.rescheduleUs || o.at - want > c_.rescheduleUs)) {
                o.at = want > nowUs ? want : nowUs;
                say(s, Verdict::ShowAt, o.f, o.at);
                ++k_.reschedules;
            }
            ++i;
        }
    }
    void program(int64_t nowUs, Step& s) {
        while (n_ > 0) {
            const int64_t due = dueOf(q_[0]);
            // Après un saut, seule la dernière image d'avant le saut compte encore : elle reste à l'écran jusqu'à la suivante.
            if (q_[0].captureUs + c_.offsetUs < floor_) {
                if ((n_ > 1 && dueOf(q_[1]) <= floor_) || refused_ > q_[0].captureUs) { say(s, Verdict::Drop, pop(), nowUs); continue; }
                if (n_ == 1 && state_ != State::Playing) return;   // une plus récente peut encore arriver
            }
            if (due > frozen_) return;
            const int64_t at = localOf(due);
            if (at > nowUs + c_.decodeLeadUs + c_.periodUs + c_.pollUs) return;
            const bool late = at < nowUs - kLateUs && n_ > 1 && localOf(dueOf(q_[1])) <= nowUs;
            const FrameReady f = pop();
            if (late) { say(s, Verdict::Drop, f, nowUs); continue; }
            // Position figée (avant le premier départ) : rien ne presse, l'image a le temps d'être décodée.
            const int64_t soon = nowUs + (state_ == State::Buffering && at <= nowUs ? c_.decodeLeadUs + c_.periodUs : 0);
            out_[m_++] = Out{f, at > soon ? at : soon, 0, false};
            say(s, Verdict::ShowAt, f, out_[m_ - 1].at);
        }
    }

    Config c_;
    Mode mode_;
    State state_ = State::Waiting;
    FrameReady q_[kFrames];
    Out out_[kFrames];
    int n_ = 0, m_ = 0;
    Counters k_;
    int64_t audioFirst_ = kNone, videoFirst_ = kNone, audioEnd_ = kNone, videoEnd_ = kNone;
    int64_t anchorPts_ = 0, anchorLocal_ = 0, startLocal_ = 0, frozen_ = INT64_MAX, floor_ = kNone, lastPoll_ = kNone, refused_ = kNone;
    int64_t startLatency_ = 0;
    double speed_ = 1.0, filtered_ = 0;
    bool learned_ = false, armed_ = false, configRejected_ = false;
};

}  // namespace tvson
