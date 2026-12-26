// Côté télé : décodeur matériel (AMediaCodec), sortie son (AAudio) et pont avec l'écran Java.
#include "../../commun/recepteur.hpp"
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <media/NdkMediaCodec.h>
#include <sys/resource.h>
#include <algorithm>
#include <thread>
#include <time.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "EcranSansFil", __VA_ARGS__)
using namespace tvson;
static int64_t clockUs() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return int64_t(t.tv_sec) * 1000000 + t.tv_nsec / 1000; }

class CodecDecoder : public VideoDecoder {
public:
    explicit CodecDecoder(ANativeWindow* w) : win_(w) {}
    ~CodecDecoder() override { close(); }
    bool configure(int codec, int w, int h, int fps) override {
        close(); const char* mime = codec ? "video/avc" : "video/hevc";
        c_ = AMediaCodec_createDecoderByType(mime); if (!c_) { LOG("pas de décodeur %s", mime); return false; }
        AMediaFormat* f = AMediaFormat_new(); AMediaFormat_setString(f, "mime", mime); AMediaFormat_setInt32(f, "width", w); AMediaFormat_setInt32(f, "height", h); AMediaFormat_setInt32(f, "frame-rate", fps);
        AMediaFormat_setInt32(f, "low-latency", 1); AMediaFormat_setInt32(f, "priority", 0); AMediaFormat_setInt32(f, "max-input-size", 4 << 20);
        AMediaFormat_setInt32(f, "color-standard", 1); AMediaFormat_setInt32(f, "color-transfer", 3); AMediaFormat_setInt32(f, "color-range", 2);
        using Rate = int32_t (*)(ANativeWindow*, float, int8_t);
        static const Rate rate = [] { void* l = dlopen("libnativewindow.so", RTLD_NOW); return l ? reinterpret_cast<Rate>(dlsym(l, "ANativeWindow_setFrameRate")) : nullptr; }();   // Android 11 et plus
        if (rate) rate(win_, float(fps), 0);
        using Set = media_status_t (*)(AMediaCodec*, void (*)(AMediaCodec*, void*, int64_t, int64_t), void*);
        static const Set set = reinterpret_cast<Set>(dlsym(dlopen("libmediandk.so", RTLD_NOW), "AMediaCodec_setOnFrameRenderedCallback"));   // Android 13 et plus
        media_status_t r = AMediaCodec_configure(c_, f, win_, nullptr, 0); AMediaFormat_delete(f);
        if (r == AMEDIA_OK) r = AMediaCodec_start(c_);
        const media_status_t cb = r == AMEDIA_OK && set ? set(c_, [](AMediaCodec*, void* u, int64_t pts, int64_t ns) { auto* d = static_cast<CodecDecoder*>(u); std::lock_guard<std::mutex> l(d->rm_); if (d->rq_.size() < 200) d->rq_.push_back({uint32_t(pts / 1000), ns / 1000}); }, this) : AMEDIA_ERROR_UNSUPPORTED;
        LOG("retour d'affichage : %d", int(cb));
        char* n = nullptr; if (AMediaCodec_getName(c_, &n) == AMEDIA_OK && n) { LOG("décodeur %s, %dx%d, état %d", n, w, h, int(r)); AMediaCodec_releaseName(c_, n); }
        bad_ = r != AMEDIA_OK; return !bad_;
    }
    bool feed(uint32_t id, const Bytes& d, bool key) override {
        const ssize_t i = AMediaCodec_dequeueInputBuffer(c_, 0); if (i < 0) { if (i != AMEDIACODEC_INFO_TRY_AGAIN_LATER) bad_ = true; return false; }
        size_t cap = 0; uint8_t* p = AMediaCodec_getInputBuffer(c_, size_t(i), &cap); if (!p || cap < d.size()) { bad_ = true; return false; }
        std::memcpy(p, d.data(), d.size()); if (AMediaCodec_queueInputBuffer(c_, size_t(i), 0, d.size(), uint64_t(id) * 1000, key ? 1 : 0) != AMEDIA_OK) bad_ = true;
        return true;
    }
    bool output(uint32_t& id) override {
        AMediaCodecBufferInfo b; ssize_t i;
        while ((i = AMediaCodec_dequeueOutputBuffer(c_, &b, 0)) == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || i == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {}
        if (i < 0) { if (i != AMEDIACODEC_INFO_TRY_AGAIN_LATER) bad_ = true; return false; }
        id = uint32_t(b.presentationTimeUs / 1000); held_[id] = size_t(i); return true;
    }
    void show(uint32_t id, int64_t at) override { auto h = held_.find(id); if (h == held_.end()) return; const int64_t now = clockUs(); out_[id] = {now, at > now + 500 ? at : 0}; if (out_.size() > 200) out_.erase(out_.begin()); if (at > now + 500) AMediaCodec_releaseOutputBufferAtTime(c_, h->second, at * 1000); else AMediaCodec_releaseOutputBufferAtTime(c_, h->second, now * 1000); held_.erase(h); }
    void drop(uint32_t id) override { auto h = held_.find(id); if (h == held_.end()) return; AMediaCodec_releaseOutputBuffer(c_, h->second, false); held_.erase(h); }
    bool rendered(uint32_t& id, int64_t& at) override { std::lock_guard<std::mutex> l(rm_); if (rq_.empty()) return false; id = rq_.front().first; at = rq_.front().second; rq_.pop_front();
        auto o = out_.find(id); if (o != out_.end()) { (o->second.second ? late_ : comp_).push_back(int32_t(at - (o->second.second ? o->second.second : o->second.first))); out_.erase(o); }
        if (++seen_ % 600 == 0) { stat("remise vers affichage", comp_); stat("heure prevue vers affichage", late_); }
        return true; }
    bool failed() const override { return bad_; }
    void close() override { if (c_) { AMediaCodec_stop(c_); AMediaCodec_delete(c_); c_ = nullptr; } held_.clear(); out_.clear(); comp_.clear(); late_.clear(); seen_ = 0; std::lock_guard<std::mutex> l(rm_); rq_.clear(); bad_ = false; }
private:
    static void stat(const char* n, std::vector<int32_t>& v) { if (v.size() > 50) { std::sort(v.begin(), v.end()); LOG("%s : mediane %.1f, p95 %.1f, p99 %.1f ms, %d images", n, v[v.size() / 2] / 1000., v[v.size() * 95 / 100] / 1000., v[v.size() * 99 / 100] / 1000., int(v.size())); } v.clear(); }
    std::map<uint32_t, std::pair<int64_t, int64_t>> out_; std::vector<int32_t> comp_, late_; int seen_ = 0;
    ANativeWindow* win_; AMediaCodec* c_ = nullptr; std::map<uint32_t, size_t> held_; std::mutex rm_; std::deque<std::pair<uint32_t, int64_t>> rq_; std::atomic<bool> bad_{false};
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

struct App { ANativeWindow* win; CodecDecoder dec; Speaker spk; Receiver rx; std::atomic<bool> run{true}; std::thread th; explicit App(ANativeWindow* w) : win(w), dec(w), rx(dec, spk) {} };
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_sound(JNIEnv*, jclass, jint u, jint c, jint b, jint p, jint x) { opt = {u, c, b, p, x}; }
static App* g = nullptr;   // touché seulement par le fil de l'écran

static void saveKeys(const std::string& path, const std::vector<Key>& v) { const std::string t = path + ".tmp"; if (FILE* f = fopen(t.c_str(), "wb")) { for (const Key& k : v) fwrite(k.data(), 1, 32, f); const bool ok = fclose(f) == 0; if (ok) rename(t.c_str(), path.c_str()); } }

extern "C" JNIEXPORT jboolean JNICALL Java_fr_telesansfil_recepteur_MainActivity_start(JNIEnv* e, jclass, jobject surface, jstring dir, jstring name) {
    if (g) return JNI_TRUE;
    ANativeWindow* w = ANativeWindow_fromSurface(e, surface); if (!w) return JNI_FALSE;
    auto str = [&](jstring s) { const char* c = e->GetStringUTFChars(s, nullptr); std::string r(c); e->ReleaseStringUTFChars(s, c); return r; };
    const std::string path = str(dir) + "/pc-associes"; auto* a = new App(w); a->rx.link.name = str(name);
    if (FILE* f = fopen(path.c_str(), "rb")) { Key k; while (fread(k.data(), 1, 32, f) == 32) a->rx.link.known.push_back(k); fclose(f); }
    a->rx.onNewKey = [a, path](const Key&) { auto& v = a->rx.link.known; if (v.size() > 8) v.erase(v.begin()); saveKeys(path, v); };
    if (!a->rx.open()) { LOG("port occupé"); ANativeWindow_release(w); delete a; return JNI_FALSE; }
    a->th = std::thread([a] { setpriority(0, 0, -8); int64_t next = 0; while (a->run) { a->rx.step(clockUs, 1); const int64_t t = clockUs(); if (t > next) { next = t + 10000000; const std::string s = a->rx.tuning(); if (!s.empty()) LOG("%s", s.c_str()); } } }); g = a; return JNI_TRUE;
}
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_stop(JNIEnv*, jclass) {
    if (!g) return;
    g->rx.userStop(); std::this_thread::sleep_for(std::chrono::milliseconds(20)); g->run = false; g->th.join(); g->spk.close(); g->dec.close(); ANativeWindow_release(g->win); delete g; g = nullptr;
}
extern "C" JNIEXPORT void JNICALL Java_fr_telesansfil_recepteur_MainActivity_command(JNIEnv*, jclass, jint c) { if (g) { if (c == 1) g->rx.userAccept(); else if (c == 2) g->rx.userRefuse(); else if (c == 3) g->rx.userStop(); } }
extern "C" JNIEXPORT jobjectArray JNICALL Java_fr_telesansfil_recepteur_MainActivity_status(JNIEnv* e, jclass) {
    Receiver::Status s; if (g) s = g->rx.status(); const Report& r = s.report; char t[700]; static const char* names[] = {"attente", "réserve", "lecture"};
    std::snprintf(t, sizeof t, "%dx%d %s   %s\nlatence image %.0f ms (p99 %.0f)   son %.0f ms\ndécodage %.1f ms (p99 %.1f)   aller-retour réseau %.1f ms\nimages %u   jetées %u   arrêts communs %u\npaquets perdus %u   récupérés %u   abandonnés %u\nécart image/son %.0f ms   état %s", s.cfg.w, s.cfg.h, s.cfg.codec ? "H.264" : "HEVC", s.cfg.locked ? "verrouillé" : "rapide",
        r.totalP50 / 10., r.totalP99 / 10., r.audioTotal / 10., r.decodeP50 / 10., r.decodeP99 / 10., r.rtt / 10., r.shown, r.dropped, r.stalls, r.missing, r.recovered, r.abandoned, r.avError / 10., names[r.state < 3 ? r.state : 0]);
    const std::string v[] = {s.connected ? "1" : "0", std::to_string(s.pairing), s.code, s.pc, s.configured && s.cfg.video ? "1" : "0", s.configured && s.cfg.audio ? "1" : "0", s.cfg.locked ? "1" : "0", t};
    jobjectArray a = e->NewObjectArray(8, e->FindClass("java/lang/String"), nullptr); for (int i = 0; i < 8; ++i) { jstring j = e->NewStringUTF(v[i].c_str()); e->SetObjectArrayElement(a, i, j); e->DeleteLocalRef(j); } return a;
}
