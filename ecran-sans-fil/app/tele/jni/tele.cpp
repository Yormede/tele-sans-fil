// Côté télé : décodeur matériel (AMediaCodec), sortie son (AAudio) et pont avec l'écran Java.
#include "../../commun/recepteur.hpp"
#include "../../commun/journal.hpp"
#include <aaudio/AAudio.h>
#include <android/choreographer.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <media/NdkMediaCodec.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <algorithm>
#include <condition_variable>
#include <cstdarg>
#include <functional>
#include <thread>
#include <time.h>
using namespace tvson;
static Journal journal; static std::string journalDir;
__attribute__((format(printf, 1, 2))) static void LOG(const char* f, ...) { char t[900]; va_list a; va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a); __android_log_write(ANDROID_LOG_INFO, "EcranSansFil", t); journal.note(t); }
static int64_t clockUs() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return int64_t(t.tv_sec) * 1000000 + t.tv_nsec / 1000; }

// Suit le calendrier d'affichage du système : dernière limite pour remettre une image, et heure où elle paraîtra.
// N'inclut pas le balayage ni le traitement d'image de la dalle.
class DisplayClock {
public:
    ~DisplayClock() { stop(); }
    void start() {
        if (th_.joinable()) return;
        run_ = true; th_ = std::thread([this] {
            void* l = dlopen("libandroid.so", RTLD_NOW); auto s = [&](const char* n) { return l ? dlsym(l, n) : nullptr; };
            post_ = reinterpret_cast<Post>(s("AChoreographer_postVsyncCallback")); index_ = reinterpret_cast<Index>(s("AChoreographerFrameCallbackData_getPreferredFrameTimelineIndex"));
            present_ = reinterpret_cast<At>(s("AChoreographerFrameCallbackData_getFrameTimelineExpectedPresentationTimeNanos")); limit_ = reinterpret_cast<At>(s("AChoreographerFrameCallbackData_getFrameTimelineDeadlineNanos"));
            if (!post_ || !index_ || !present_ || !limit_) { LOG("calendrier d'affichage absent"); return; }   // avant Android 13
            ALooper_prepare(0); ch_ = AChoreographer_getInstance(); if (!ch_) return;
            post_(ch_, tick, this); while (run_) ALooper_pollOnce(100, nullptr, nullptr, nullptr);
        });
    }
    void stop() { run_ = false; if (th_.joinable()) th_.join(); seen_ = 0; }
    int64_t age(int64_t t) { std::lock_guard<std::mutex> l(m_); return seen_ ? t - seen_ : -1; }   // depuis le dernier signal de l'écran
    int64_t expectedAt(int64_t us) {
        std::lock_guard<std::mutex> l(m_); if (!seen_ || us - seen_ > 200000) return 0;
        int64_t k = (us - deadline_) / kPeriod; while (deadline_ + k * kPeriod < us) ++k;
        while (deadline_ + (k - 1) * kPeriod >= us) --k;
        return shown_ + k * kPeriod;
    }
private:
    using Data = AChoreographerFrameCallbackData; using Post = void (*)(AChoreographer*, void (*)(const Data*, void*), void*); using Index = size_t (*)(const Data*); using At = int64_t (*)(const Data*, size_t);
    static constexpr int64_t kPeriod = 16667;   // prolonge de quelques périodes au plus, l'écart avec 59,94 Hz reste négligeable
    static void tick(const Data* d, void* u) { auto* c = static_cast<DisplayClock*>(u); const size_t i = c->index_(d); { std::lock_guard<std::mutex> l(c->m_); c->shown_ = c->present_(d, i) / 1000; c->deadline_ = c->limit_(d, i) / 1000; if (!c->seen_) LOG("affichage : image à remettre %.2f ms avant de paraître", double(c->shown_ - c->deadline_) / 1000); c->seen_ = clockUs(); } if (c->run_) c->post_(c->ch_, tick, u); }
    Post post_ = nullptr; Index index_ = nullptr; At present_ = nullptr, limit_ = nullptr; AChoreographer* ch_ = nullptr; std::mutex m_; int64_t shown_ = 0, deadline_ = 0, seen_ = 0; std::atomic<bool> run_{false}; std::thread th_;
};

#include "essai_file.hpp"
static std::atomic<int> testBlock{0}, testHeal{1};   // essais : plus rien ne sort après testBlock secondes, jusqu'à la testHeal-ième relance
class CodecDecoder : public VideoDecoder {
public:
    explicit CodecDecoder(ANativeWindow* w) : win_(w), wake_(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {}
    ~CodecDecoder() override { close(); if (wake_ >= 0) ::close(wake_); }
    void window(ANativeWindow* w) { win_ = w; }   // décodeur fermé seulement
    void hdr10(const uint8_t* m) override { hdr_ = m; if (m) std::memcpy(meta_, m, sizeof meta_); }
    bool configure(int codec, int w, int h, int fps) override {
        close(); if (!win_) return false; if (stuck() && ++opens_ >= testHeal) testBlock = 0; if (!born_) born_ = clockUs(); const char* mime = codec ? "video/avc" : "video/hevc";
        c_ = AMediaCodec_createDecoderByType(mime); if (!c_) { LOG("pas de décodeur %s", mime); return false; }
        AMediaFormat* f = AMediaFormat_new(); AMediaFormat_setString(f, "mime", mime); AMediaFormat_setInt32(f, "width", w); AMediaFormat_setInt32(f, "height", h); AMediaFormat_setInt32(f, "frame-rate", fps);
        AMediaFormat_setInt32(f, "low-latency", 1); AMediaFormat_setInt32(f, "priority", 0); AMediaFormat_setInt32(f, "max-input-size", 4 << 20);
        AMediaFormat_setInt32(f, "color-standard", hdr_ ? 6 : 1); AMediaFormat_setInt32(f, "color-transfer", hdr_ ? 6 : 3); AMediaFormat_setInt32(f, "color-range", 2);
        if (hdr_) { AMediaFormat_setBuffer(f, "hdr-static-info", meta_, sizeof meta_); AMediaFormat_setInt32(f, "profile", 0x1000); }   // HEVCProfileMain10HDR10
        using Rate = int32_t (*)(ANativeWindow*, float, int8_t);
        static const Rate rate = [] { void* l = dlopen("libnativewindow.so", RTLD_NOW); return l ? reinterpret_cast<Rate>(dlsym(l, "ANativeWindow_setFrameRate")) : nullptr; }();   // Android 11 et plus
        if (rate) rate(win_, float(fps), 0);
        using Set = media_status_t (*)(AMediaCodec*, void (*)(AMediaCodec*, void*, int64_t, int64_t), void*);
        static const Set set = reinterpret_cast<Set>(dlsym(dlopen("libmediandk.so", RTLD_NOW), "AMediaCodec_setOnFrameRenderedCallback"));   // Android 13 et plus
        // Le décodeur prévient lui-même : une image prête réveille la boucle tout de suite.
        AMediaCodecOnAsyncNotifyCallback cb{};
        cb.onAsyncInputAvailable = [](AMediaCodec*, void* u, int32_t i) { auto* d = static_cast<CodecDecoder*>(u); { std::lock_guard<std::mutex> l(d->rm_); d->in_.push_back(size_t(i)); } d->wake(); };
        cb.onAsyncOutputAvailable = [](AMediaCodec*, void* u, int32_t i, AMediaCodecBufferInfo* b) { auto* d = static_cast<CodecDecoder*>(u); { std::lock_guard<std::mutex> l(d->rm_); d->out_.push_back({uint32_t(b->presentationTimeUs / 1000), size_t(i)}); } d->wake(); };
        cb.onAsyncFormatChanged = [](AMediaCodec*, void*, AMediaFormat*) {};
        cb.onAsyncError = [](AMediaCodec*, void* u, media_status_t e, int32_t, const char* t) { LOG("décodeur en erreur %d : %s", int(e), t ? t : ""); static_cast<CodecDecoder*>(u)->bad_ = true; };
        vsync_.start(); bad_ = false; AMediaCodec_setAsyncNotifyCallback(c_, cb, this);
        media_status_t r = AMediaCodec_configure(c_, f, win_, nullptr, 0); AMediaFormat_delete(f);
        if (r == AMEDIA_OK && set) set(c_, [](AMediaCodec*, void* u, int64_t pts, int64_t ns) { auto* d = static_cast<CodecDecoder*>(u); std::lock_guard<std::mutex> l(d->rm_); if (d->rq_.size() < 200) d->rq_.push_back({uint32_t(pts / 1000), ns / 1000}); }, this);
        if (r == AMEDIA_OK) r = AMediaCodec_start(c_);
        char* n = nullptr; if (AMediaCodec_getName(c_, &n) == AMEDIA_OK && n) { LOG("décodeur %s, %dx%d%s, état %d", n, w, h, hdr_ ? " HDR10" : "", int(r)); AMediaCodec_releaseName(c_, n); }
        if (r != AMEDIA_OK) bad_ = true;
        return !bad_;
    }
    bool feed(uint32_t id, const Bytes& d, bool key) override {
        size_t i; { std::lock_guard<std::mutex> l(rm_); if (in_.empty()) return false; i = in_.front(); in_.pop_front(); }
        size_t cap = 0; uint8_t* p = AMediaCodec_getInputBuffer(c_, i, &cap); if (!p || cap < d.size()) { bad_ = true; return false; }
        std::memcpy(p, d.data(), d.size()); if (AMediaCodec_queueInputBuffer(c_, i, 0, d.size(), uint64_t(id) * 1000, key ? 1 : 0) != AMEDIA_OK) bad_ = true;
        return true;
    }
    bool output(uint32_t& id) override {
        uint64_t n; (void)!read(wake_, &n, sizeof n);   // remise à zéro du réveil avant de regarder la file
        if (stuck()) return false;
        std::lock_guard<std::mutex> l(rm_); if (out_.empty()) return false;
        id = out_.front().first; held_[id] = out_.front().second; out_.pop_front(); return true;
    }
    void show(uint32_t id, int64_t at) override { auto h = held_.find(id); if (h == held_.end()) return; if (QueueTrial::frame()) { drop(id); return; } if (at > clockUs() + 500 && !QueueTrial::now) AMediaCodec_releaseOutputBufferAtTime(c_, h->second, at * 1000); else AMediaCodec_releaseOutputBuffer(c_, h->second, true); held_.erase(h); }
    void drop(uint32_t id) override { auto h = held_.find(id); if (h == held_.end()) return; AMediaCodec_releaseOutputBuffer(c_, h->second, false); held_.erase(h); }
    bool rendered(uint32_t& id, int64_t& at) override { std::lock_guard<std::mutex> l(rm_); if (rq_.empty()) return false; id = rq_.front().first; at = rq_.front().second; rq_.pop_front(); return true; }
    int64_t expectedAt(int64_t t) override { return vsync_.expectedAt(t); }
    int64_t vsyncAge(int64_t t) { return vsync_.age(t); }
    int wakeFd() const override { return wake_; }
    bool failed() const override { return bad_; }
    void close() override { if (c_) { AMediaCodec_stop(c_); AMediaCodec_delete(c_); c_ = nullptr; } held_.clear(); std::lock_guard<std::mutex> l(rm_); rq_.clear(); in_.clear(); out_.clear(); bad_ = false; }
private:
    bool stuck() const { const int b = testBlock; return b && born_ && clockUs() - born_ > b * 1000000ll; }
    bool hdr_ = false; uint8_t meta_[25]{}; int64_t born_ = 0; int opens_ = 0;
    void wake() { const uint64_t one = 1; (void)!write(wake_, &one, sizeof one); }
    DisplayClock vsync_; ANativeWindow* win_; const int wake_; std::deque<size_t> in_; std::deque<std::pair<uint32_t, size_t>> out_; AMediaCodec* c_ = nullptr; std::map<uint32_t, size_t> held_; std::mutex rm_; std::deque<std::pair<uint32_t, int64_t>> rq_; std::atomic<bool> bad_{false};
};

struct SoundOption { int usage = AAUDIO_USAGE_MEDIA, content = AAUDIO_CONTENT_TYPE_MOVIE, bursts = 1, perf = 0, exclusive = 0; }; static SoundOption opt;   // essais
class Speaker : public AudioOut {   // AAudio se rabat de lui-même sur AudioTrack si la voie rapide manque
public:
    ~Speaker() override { close(); }
    bool open(std::function<void(int16_t*, int)> r) override {
        close(); r_ = std::move(r); bad_ = false;
        for (aaudio_performance_mode_t m : {AAUDIO_PERFORMANCE_MODE_LOW_LATENCY, AAUDIO_PERFORMANCE_MODE_NONE}) {
            AAudioStreamBuilder* b = nullptr; if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
            AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16); AAudioStreamBuilder_setChannelCount(b, 2); AAudioStreamBuilder_setSampleRate(b, 48000); AAudioStreamBuilder_setPerformanceMode(b, m); AAudioStreamBuilder_setUsage(b, opt.usage); if (opt.content) AAudioStreamBuilder_setContentType(b, opt.content); if (opt.exclusive) AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_EXCLUSIVE); if (opt.perf) AAudioStreamBuilder_setPerformanceMode(b, opt.perf);
            AAudioStreamBuilder_setDataCallback(b, [](AAudioStream*, void* u, void* d, int32_t n) -> aaudio_data_callback_result_t { static_cast<Speaker*>(u)->r_(static_cast<int16_t*>(d), n); return AAUDIO_CALLBACK_RESULT_CONTINUE; }, this);
            AAudioStreamBuilder_setErrorCallback(b, [](AAudioStream*, void* u, aaudio_result_t e) { LOG("son interrompu : %s", AAudio_convertResultToText(e)); static_cast<Speaker*>(u)->bad_ = true; }, this);
            const aaudio_result_t e = AAudioStreamBuilder_openStream(b, &s_); AAudioStreamBuilder_delete(b);
            if (e == AAUDIO_OK && AAudioStream_getSampleRate(s_) == 48000 && AAudioStream_getChannelCount(s_) == 2 && AAudioStream_getFormat(s_) == AAUDIO_FORMAT_PCM_I16) {
                AAudioStream_setBufferSizeInFrames(s_, AAudioStream_getFramesPerBurst(s_) * opt.bursts);
                if (AAudioStream_requestStart(s_) == AAUDIO_OK) { LOG("son : mode %d, partage %d, salve %d, tampon %d/%d", AAudioStream_getPerformanceMode(s_), AAudioStream_getSharingMode(s_), AAudioStream_getFramesPerBurst(s_), AAudioStream_getBufferSizeInFrames(s_), AAudioStream_getBufferCapacityInFrames(s_)); using Mm = bool (*)(AAudioStream*); static const Mm mm = reinterpret_cast<Mm>(dlsym(dlopen("libaaudio.so", RTLD_NOW), "AAudioStream_isMMapUsed")); LOG("son : MMAP %s", mm ? mm(s_) ? "oui" : "non" : "inconnu"); xr_ = 0; return true; }
            }
            LOG("son : mode %d refusé, %s", m, AAudio_convertResultToText(e)); if (s_) { AAudioStream_close(s_); s_ = nullptr; }
        }
        return false;
    }
    bool timestamp(int64_t& f, int64_t& us) override {
        if (!s_) return false;
        const int x = AAudioStream_getXRunCount(s_); if (x > xr_) { xr_ = x; const int b = AAudioStream_getBufferSizeInFrames(s_), u = AAudioStream_getFramesPerBurst(s_); if (b < u * 6) AAudioStream_setBufferSizeInFrames(s_, b + u); }   // craquement : une salve de marge en plus
        int64_t ns; if (AAudioStream_getTimestamp(s_, CLOCK_MONOTONIC, &f, &ns) != AAUDIO_OK) return false;
        us = ns / 1000; return true;
    }
    bool failed() const override { return bad_; }
    void close() override { if (s_) { AAudioStream_requestStop(s_); AAudioStream_close(s_); s_ = nullptr; } }
private:
    AAudioStream* s_ = nullptr; std::function<void(int16_t*, int)> r_; std::atomic<bool> bad_{false}; int xr_ = 0;
};

struct App {
    // Fait exécuter f par le fil du récepteur, et attend la fin.
    void call(std::function<void()> f) { std::unique_lock<std::mutex> l(m); job = std::move(f); has = true; cv.wait(l, [this] { return !has; }); }
    void jobs() { if (!has) return; std::lock_guard<std::mutex> l(m); job(); has = false; cv.notify_all(); }
    std::mutex m; std::condition_variable cv; std::function<void()> job; std::atomic<bool> has{false};
    std::atomic<int> shown{1}; ANativeWindow* win; CodecDecoder dec; Speaker spk; Receiver rx; std::atomic<bool> run{true}; std::thread th; explicit App(ANativeWindow* w) : win(w), dec(w), rx(dec, spk) {} };
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_sound(JNIEnv*, jclass, jint u, jint c, jint b, jint p, jint x) { opt = {u, c, b, p, x}; }
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_testQueue(JNIEnv* e, jclass, jobject control, jint layer, jint skip, jint now) {
    QueueTrial::layer = layer; QueueTrial::skip = skip; QueueTrial::now = now; if (!layer) return;
    using From = ASurfaceControl* (*)(JNIEnv*, jobject); static const From from = reinterpret_cast<From>(dlsym(dlopen("libandroid.so", RTLD_NOW), "ASurfaceControl_fromJava"));   // Android 14 et plus
    ASurfaceControl* p = control && from ? from(e, control) : nullptr; LOG("essai de file : couche %d %s", int(layer), QueueTrial::open(p) ? "ouverte" : "refusée"); if (p) ASurfaceControl_release(p);
}
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_testBlock(JNIEnv*, jclass, jint s, jint h) { testHeal = h; testBlock = s; }
// Relevés donnés par Java : retard du fil d'écran, Wi-Fi, chaleur.
static std::atomic<int> uiLate{0}, wifiDbm{0}, wifiMbps{0}, wifiMhz{0}, heat{-1};
struct Before { uint32_t p, f, i, d, h, r; int64_t cpu, at; };
static std::string traceLine(App* a, Before& b) {
    auto& t = a->rx.trace; if (!a->rx.status().connected) return "";
    rusage u{}; getrusage(RUSAGE_SELF, &u); const int64_t now = clockUs(), cpu = (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000000ll + u.ru_utime.tv_usec + u.ru_stime.tv_usec; const Before n{t.packets, t.frames, t.fed, t.decoded, t.handed, t.rendered, cpu, now};
    char s[420]; std::snprintf(s, sizeof s, "paquets=%u silence=%d images=%u entrees=%u decodees=%u remises=%u affichees=%u jetees=%u dedans=%d attente=%d etape=%d ouvertures=%u surface=%d | retards ms : reception=%lld ecran=%d synchro=%lld | wifi=%d dBm %d Mbit/s %d MHz cpu=%lld chaleur=%d",
        n.p - b.p, t.silenceMs.exchange(0), n.f - b.f, n.i - b.i, n.d - b.d, n.h - b.h, n.r - b.r, t.dropped.load(), t.inside.load(), t.gate.load(), t.stage.load(), t.resets.load(), a->shown.load(), (long long)((now - t.beat) / 1000), uiLate.load(), (long long)(a->dec.vsyncAge(now) / 1000), wifiDbm.load(), wifiMbps.load(), wifiMhz.load(), (long long)((cpu - b.cpu) * 100 / std::max<int64_t>(1, now - b.at)), heat.load());
    b = n; return s;
}
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_health(JNIEnv*, jclass, jint late, jint dbm, jint mbps, jint mhz, jint hot) { uiLate = late; wifiDbm = dbm; wifiMbps = mbps; wifiMhz = mhz; heat = hot; }
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_note(JNIEnv* e, jclass, jstring s) { const char* c = e->GetStringUTFChars(s, nullptr); LOG("%s", c); e->ReleaseStringUTFChars(s, c); }
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_journal(JNIEnv* e, jclass, jstring s) { const char* c = e->GetStringUTFChars(s, nullptr); journalDir = c; e->ReleaseStringUTFChars(s, c); }
static App* g = nullptr;   // touché seulement par le fil de l'écran

static std::atomic<int> tvCaps{0};
static void saveKeys(const std::string& path, const std::vector<Key>& v) { const std::string t = path + ".tmp"; if (FILE* f = fopen(t.c_str(), "wb")) { for (const Key& k : v) fwrite(k.data(), 1, 32, f); const bool ok = fclose(f) == 0; if (ok) rename(t.c_str(), path.c_str()); } }

extern "C" JNIEXPORT jboolean JNICALL Java_fr_telesansfil_recepteur_MainActivity_start(JNIEnv* e, jclass, jobject surface, jstring dir, jstring name) {
    ANativeWindow* w = ANativeWindow_fromSurface(e, surface); if (!w) return JNI_FALSE;
    if (g) { ANativeWindow* old = g->win; g->win = w; g->shown = 1; g->call([w] { g->rx.detach(); g->dec.window(w); g->rx.attach(); }); if (old) ANativeWindow_release(old); LOG("surface reprise"); return JNI_TRUE; }
    auto str = [&](jstring s) { const char* c = e->GetStringUTFChars(s, nullptr); std::string r(c); e->ReleaseStringUTFChars(s, c); return r; };
    const std::string path = str(dir) + "/pc-associes"; auto* a = new App(w); a->rx.link.name = str(name);
    if (FILE* f = fopen(path.c_str(), "rb")) { Key k; while (fread(k.data(), 1, 32, f) == 32) a->rx.link.known.push_back(k); fclose(f); }
    a->rx.onNewKey = [a, path](const Key&) { auto& v = a->rx.link.known; if (v.size() > 8) v.erase(v.begin()); saveKeys(path, v); };
    if (!a->rx.open()) { LOG("port occupé"); ANativeWindow_release(w); delete a; return JNI_FALSE; }
    a->th = std::thread([a] { setpriority(0, 0, -8); int64_t next = 0; while (a->run) { a->jobs(); a->rx.step(clockUs, 1); const int64_t t = clockUs(); if (t > next) { next = t + 10000000; const std::string s = a->rx.tuning(); if (!s.empty()) LOG("%s ; relances %d", s.c_str(), a->rx.unblocks_); } } }); g = a; a->rx.caps = tvCaps.load();
    if (!journalDir.empty()) { auto b = std::make_shared<Before>(); *b = {}; b->at = clockUs(); journal.start(journalDir + "/journal", [a, b] { return traceLine(a, *b); }); }
    return JNI_TRUE;
}
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_caps(JNIEnv*, jclass, jint c) { tvCaps = c; if (g) g->rx.caps = c; }
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_stop(JNIEnv*, jclass) {
    if (!g) return;
    LOG("arrêt"); QueueTrial::close(); journal.stop(); g->rx.userLeave(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); g->run = false; g->th.join(); g->spk.close(); g->dec.close(); if (g->win) ANativeWindow_release(g->win); delete g; g = nullptr;
}
// La surface disparaît : on lâche le décodeur tout de suite, mais la liaison avec le PC reste ouverte.
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_detach(JNIEnv*, jclass) { if (!g || !g->win) return; g->shown = 0; g->call([] { g->rx.detach(); g->dec.window(nullptr); }); ANativeWindow_release(g->win); g->win = nullptr; LOG("surface perdue"); }
extern "C" JNIEXPORT jint JNICALL Java_fr_telesansfil_recepteur_MainActivity_ask(JNIEnv*, jclass) { const int a = g ? int(g->rx.takeAsk(clockUs())) : 0; if (a) LOG("image bloquée : %s", a == 1 ? "nouvelle surface" : "nouvel affichage complet"); return a; }
// Essai : retard d'AAudio selon les réglages, en jouant du silence. Résultats dans le journal.
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_measureSound(JNIEnv*, jclass) {
    const SoundOption keep = opt; const int LL = AAUDIO_PERFORMANCE_MODE_LOW_LATENCY, NO = AAUDIO_PERFORMANCE_MODE_NONE;
    for (const SoundOption& o : {SoundOption{1, 3, 1, LL, 0}, SoundOption{1, 3, 2, LL, 0}, SoundOption{1, 2, 1, LL, 0}, SoundOption{1, 0, 1, LL, 0}, SoundOption{14, 0, 1, LL, 0}, SoundOption{14, 4, 1, LL, 0}, SoundOption{14, 4, 2, LL, 0}, SoundOption{13, 4, 1, LL, 0}, SoundOption{14, 4, 1, LL, 1}, SoundOption{1, 3, 1, LL, 1}, SoundOption{1, 3, 2, NO, 0}}) {
        opt = o; Speaker s; std::atomic<int64_t> frames{0}; if (!s.open([&](int16_t* p, int n) { std::memset(p, 0, size_t(n) * 4); frames += n; })) { LOG("AAudio usage %d : refusé", o.usage); continue; }
        Window w; const int64_t t0 = clockUs(); while (clockUs() - t0 < 4000000) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); int64_t f, at; if (clockUs() - t0 > 1500000 && s.timestamp(f, at)) w.add((frames - f) * 1000000 / 48000 - (clockUs() - at)); }
        LOG("AAudio usage %d, contenu %d, salves %d, mode %d, exclusif %d : médiane %.1f ms, p95 %.1f ms, %d mesures", o.usage, o.content, o.bursts, o.perf, o.exclusive, double(w.at(.5)) / 1000, double(w.at(.95)) / 1000, int(w.v.size())); s.close();
    }
    opt = keep;
}
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_testSound(JNIEnv*, jclass, jint ms) { if (g) g->rx.testSound(ms); }
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_command(JNIEnv*, jclass, jint c) { if (g) { if (c == 1) g->rx.userAccept(); else if (c == 2) g->rx.userRefuse(); else if (c == 3) g->rx.userStop(); else if (c == 5) g->rx.userNoSound(); else if (c > 10) g->rx.hint(tvson::Receiver::Hint(c - 10)); } }
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_wish(JNIEnv*, jclass, jint mode, jint sync, jint hdr, jint volume, jint go) { if (g) { tvson::Home h; h.mode = uint8_t(mode); h.sync = uint8_t(sync); h.hdr = uint8_t(hdr); h.volume = uint8_t(volume); h.extra = uint8_t(go); g->rx.wish(h); } }
extern "C" JNIEXPORT jobjectArray JNICALL Java_fr_telesansfil_recepteur_MainActivity_status(JNIEnv* e, jclass) {
    Receiver::Status s; if (g) s = g->rx.status(); const Report& r = s.report; char t[700]; static const char* names[] = {"attente", "réserve", "lecture"};
    std::snprintf(t, sizeof t, "%dx%d %s   %s\nlatence image %.0f ms (p99 %.0f)   son %.0f ms\ndécodage %.1f ms (p99 %.1f)   aller-retour réseau %.1f ms\nimages %u   jetées %u   arrêts communs %u\npaquets perdus %u   récupérés %u   abandonnés %u\nécart image/son %.0f ms   état %s", s.cfg.w, s.cfg.h, s.cfg.codec ? "H.264" : "HEVC", s.cfg.locked ? "verrouillé" : "rapide",
        r.totalP50 / 10., r.totalP99 / 10., r.audioTotal / 10., r.decodeP50 / 10., r.decodeP99 / 10., r.rtt / 10., r.shown, r.dropped, r.stalls, r.missing, r.recovered, r.abandoned, r.avError / 10., names[r.state < 3 ? r.state : 0]);
    const std::string v[] = {s.connected ? "1" : "0", std::to_string(s.pairing), s.code, s.pc, s.configured && s.cfg.video ? "1" : "0", s.configured && s.cfg.audio ? "1" : "0", s.cfg.locked ? "1" : "0", t, std::to_string(s.blocked), s.waiting ? "1" : "0", s.lost ? "1" : "0", std::to_string(s.silentUs / 1000), std::to_string(s.soundLostUs / 1000), s.noSound ? "1" : "0", s.flowing ? "1" : "0",
        s.connected && s.homeAt ? std::to_string(s.home.mode) + ";" + std::to_string(s.home.sync) + ";" + std::to_string(s.home.hdr) + ";" + std::to_string(s.home.volume) + ";" + std::to_string(s.home.extra) : "",
        s.configured && r.totalP50 ? std::to_string(s.cfg.w) + ";" + std::to_string(s.cfg.h) + ";" + std::to_string(s.cfg.fps) + ";" + std::to_string(r.totalP50 / 10) + ";" + std::to_string(r.audioTotal / 10) : ""};
    const jsize n = jsize(std::size(v)); jobjectArray a = e->NewObjectArray(n, e->FindClass("java/lang/String"), nullptr); for (jsize i = 0; i < n; ++i) { jstring j = e->NewStringUTF(v[i].c_str()); e->SetObjectArrayElement(a, i, j); e->DeleteLocalRef(j); } return a;
}
