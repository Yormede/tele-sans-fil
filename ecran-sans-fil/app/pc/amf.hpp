// Encodeur AMD par l'API AMF directe (DLL du pilote) : plus rapide que le même encodeur vu à travers Media Foundation.
#pragma once
#include "com.hpp"
#include "tiers/amf/core/Factory.h"
#include "hdr.hpp"
#include "tiers/amf/components/ColorSpace.h"
#include "tiers/amf/components/VideoEncoderHEVC.h"
#include <d3d11_4.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

class Amf {
public:
    struct Packet { const uint8_t* data; size_t size; int64_t tag; bool key; };
    using Out = std::function<void(const Packet&)>;
    static inline int preset = AMF_VIDEO_ENCODER_HEVC_QUALITY_PRESET_SPEED; static inline double reserve = 1; static inline std::vector<std::pair<const wchar_t*, amf_int64>> tune;   // reserve : taille maximale d'une image, en multiples de la moyenne
    ~Amf() { close(); }
    static bool supports(const LUID& id) { ComPtr<IDXGIFactory1> f; ComPtr<IDXGIAdapter1> a; if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) return false; for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; ++i) { DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d); if (!memcmp(&d.AdapterLuid, &id, sizeof id)) return d.VendorId == 0x1002; } return false; }

    // bgra : l'encodeur convertit lui-même les couleurs, sinon l'image arrive en NV12.
    void open(ID3D11Device* dev, int w, int h, int fps, int kbps, bool bgra, Out out, const Hdr10* hdr = nullptr) {
        close(); out_ = std::move(out); fps_ = fps;
        const HMODULE dll = LoadLibraryExW(AMF_DLL_NAME, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); if (!dll) throw std::runtime_error("AMF absent de ce PC");   // gardée jusqu'à la fin du programme
        auto init = reinterpret_cast<AMFInit_Fn>(GetProcAddress(dll, AMF_INIT_FUNCTION_NAME)); amf::AMFFactory* f = nullptr; if (!init) throw std::runtime_error("AMF absent de ce PC");
        ok(init(AMF_FULL_VERSION, &f), "version du pilote"); ok(f->CreateContext(&ctx_), "contexte"); ok(ctx_->InitDX11(dev), "Direct3D"); ok(f->CreateComponent(ctx_, AMFVideoEncoder_HEVC, &enc_), "encodeur HEVC");
        must(AMF_VIDEO_ENCODER_HEVC_USAGE, amf_int64(AMF_VIDEO_ENCODER_HEVC_USAGE_ULTRA_LOW_LATENCY)); must(AMF_VIDEO_ENCODER_HEVC_FRAMESIZE, AMFConstructSize(w, h)); must(AMF_VIDEO_ENCODER_HEVC_FRAMERATE, AMFConstructRate(fps, 1));
        may(AMF_VIDEO_ENCODER_HEVC_QUALITY_PRESET, amf_int64(preset)); must(AMF_VIDEO_ENCODER_HEVC_RATE_CONTROL_METHOD, amf_int64(AMF_VIDEO_ENCODER_HEVC_RATE_CONTROL_METHOD_CBR)); rate(kbps);
        may(AMF_VIDEO_ENCODER_HEVC_FILLER_DATA_ENABLE, false); may(AMF_VIDEO_ENCODER_HEVC_LOWLATENCY_MODE, true); may(AMF_VIDEO_ENCODER_HEVC_MAX_NUM_REFRAMES, amf_int64(1)); may(AMF_VIDEO_ENCODER_HEVC_SLICES_PER_FRAME, amf_int64(1));
        may(AMF_VIDEO_ENCODER_HEVC_GOP_SIZE, amf_int64(0)); may(AMF_VIDEO_ENCODER_HEVC_QUERY_TIMEOUT, amf_int64(50)); may(AMF_VIDEO_ENCODER_HEVC_NOMINAL_RANGE, false);
        may(AMF_VIDEO_ENCODER_HEVC_OUTPUT_COLOR_PROFILE, amf_int64(AMF_VIDEO_CONVERTER_COLOR_PROFILE_709)); may(AMF_VIDEO_ENCODER_HEVC_OUTPUT_TRANSFER_CHARACTERISTIC, amf_int64(AMF_COLOR_TRANSFER_CHARACTERISTIC_BT709)); may(AMF_VIDEO_ENCODER_HEVC_OUTPUT_COLOR_PRIMARIES, amf_int64(AMF_COLOR_PRIMARIES_BT709));
        if (hdr) {
            must(AMF_VIDEO_ENCODER_HEVC_PROFILE, amf_int64(AMF_VIDEO_ENCODER_HEVC_PROFILE_MAIN_10)); must(AMF_VIDEO_ENCODER_HEVC_COLOR_BIT_DEPTH, amf_int64(AMF_COLOR_BIT_DEPTH_10));
            for (auto k : {AMF_VIDEO_ENCODER_HEVC_INPUT_COLOR_PROFILE, AMF_VIDEO_ENCODER_HEVC_OUTPUT_COLOR_PROFILE}) must(k, amf_int64(AMF_VIDEO_CONVERTER_COLOR_PROFILE_2020));
            for (auto k : {AMF_VIDEO_ENCODER_HEVC_INPUT_TRANSFER_CHARACTERISTIC, AMF_VIDEO_ENCODER_HEVC_OUTPUT_TRANSFER_CHARACTERISTIC}) must(k, amf_int64(AMF_COLOR_TRANSFER_CHARACTERISTIC_SMPTE2084));
            for (auto k : {AMF_VIDEO_ENCODER_HEVC_INPUT_COLOR_PRIMARIES, AMF_VIDEO_ENCODER_HEVC_OUTPUT_COLOR_PRIMARIES}) must(k, amf_int64(AMF_COLOR_PRIMARIES_BT2020));
            amf::AMFBufferPtr b; ok(ctx_->AllocBuffer(amf::AMF_MEMORY_HOST, sizeof(AMFHDRMetadata), &b), "données HDR"); *static_cast<AMFHDRMetadata*>(b->GetNative()) = {{34000, 16000}, {13250, 34500}, {7500, 3000}, {15635, 16450}, amf_uint32(hdr->maxNits * 10000), amf_uint32(hdr->minNits * 10000), amf_uint16(hdr->maxCll), amf_uint16(hdr->maxFall)};
            must(AMF_VIDEO_ENCODER_HEVC_INPUT_HDR_METADATA, amf::AMFInterfacePtr(b));
        }
        for (auto& t : tune) if (enc_->SetProperty(t.first, t.second) != AMF_OK) printf("  refusé : %ls\n", t.first);
        ok(enc_->Init(hdr ? amf::AMF_SURFACE_P010 : bgra ? amf::AMF_SURFACE_BGRA : amf::AMF_SURFACE_NV12, w, h), "réglages");
        stop_ = failed_ = false; busy_ = 0; th_ = std::thread([this] { loop(); });
    }
    void close() {
        { std::lock_guard<std::mutex> l(m_); stop_ = true; } cv_.notify_all(); if (th_.joinable()) th_.join();
        if (enc_) enc_->Terminate(); enc_ = nullptr; if (ctx_) ctx_->Terminate(); ctx_ = nullptr;
    }
    bool failed() const { return failed_; }
    void bitrate(int kbps) { rate(kbps); }
    bool wait(int ms) { std::unique_lock<std::mutex> l(m_); return cv_.wait_for(l, std::chrono::milliseconds(ms), [&] { return busy_ < 3 || stop_ || failed_; }) && busy_ < 3 && !failed_; }
    void texture(ID3D11Texture2D* t, int64_t tag, bool key) {
        amf::AMFSurfacePtr s; ok(ctx_->CreateSurfaceFromDX11Native(t, &s, nullptr), "texture"); s->SetPts(tag);
        if (key) { s->SetProperty(AMF_VIDEO_ENCODER_HEVC_FORCE_PICTURE_TYPE, amf_int64(AMF_VIDEO_ENCODER_HEVC_PICTURE_TYPE_IDR)); s->SetProperty(AMF_VIDEO_ENCODER_HEVC_INSERT_HEADER, true); }
        { std::lock_guard<std::mutex> l(m_); ++busy_; }
        const AMF_RESULT r = enc_->SubmitInput(s); if (r != AMF_OK) { std::lock_guard<std::mutex> l(m_); --busy_; ok(r, "encodage"); }
        cv_.notify_all();
    }

private:
    void ok(AMF_RESULT r, const char* w) { if (r != AMF_OK) throw std::runtime_error(std::string("AMF, ") + w + " : erreur " + std::to_string(int(r))); }
    template <class T> void must(const wchar_t* k, const T& v) { ok(enc_->SetProperty(k, v), "réglage obligatoire"); }
    template <class T> void may(const wchar_t* k, const T& v) { enc_->SetProperty(k, v); }   // absent des puces plus anciennes
    void rate(int kbps) { const amf_int64 b = amf_int64(kbps) * 1000; may(AMF_VIDEO_ENCODER_HEVC_TARGET_BITRATE, b); may(AMF_VIDEO_ENCODER_HEVC_PEAK_BITRATE, b); may(AMF_VIDEO_ENCODER_HEVC_VBV_BUFFER_SIZE, amf_int64(double(b) / fps_ * reserve)); }
    void loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        for (;;) {
            { std::unique_lock<std::mutex> l(m_); cv_.wait(l, [&] { return stop_ || busy_ > 0; }); if (stop_) return; }
            amf::AMFDataPtr d; const AMF_RESULT r = enc_->QueryOutput(&d);   // attend au plus QUERY_TIMEOUT, sans boucle active
            if (r == AMF_REPEAT || (r == AMF_OK && !d)) { Sleep(0); continue; }
            if (r != AMF_OK) { failed_ = true; cv_.notify_all(); return; }
            amf::AMFBufferPtr b(d); amf_int64 type = 0; b->GetProperty(AMF_VIDEO_ENCODER_HEVC_OUTPUT_DATA_TYPE, &type);
            if (!stop_) out_({static_cast<const uint8_t*>(b->GetNative()), b->GetSize(), b->GetPts(), type == AMF_VIDEO_ENCODER_HEVC_OUTPUT_DATA_TYPE_IDR});
            { std::lock_guard<std::mutex> l(m_); --busy_; } cv_.notify_all();
        }
    }
    Out out_; amf::AMFContextPtr ctx_; amf::AMFComponentPtr enc_; std::thread th_; std::mutex m_; std::condition_variable cv_; std::atomic<bool> stop_{false}, failed_{false}; int busy_ = 0, fps_ = 60;
};
