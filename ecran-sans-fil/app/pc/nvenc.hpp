// Encodeur NVIDIA par l'API NVENC directe (DLL du pilote), pour les PC où Media Foundation la refuse.
// L'image peut venir d'une texture de la carte NVIDIA, ou de la mémoire quand l'écran est sur une autre carte.
#pragma once
#include "com.hpp"
#include "hdr.hpp"
#include "tiers/nvEncodeAPI.h"
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

class Nvenc {
public:
    struct Packet { const uint8_t* data; size_t size; int64_t tag; bool key; };
    using Out = std::function<void(const Packet&)>;
    ~Nvenc() { close(); }
    static int adapter() {   // indice DXGI de la première carte NVIDIA, -1 sinon
        ComPtr<IDXGIFactory1> f; if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) return -1;
        ComPtr<IDXGIAdapter1> a; for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; ++i) { DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d); if (d.VendorId == 0x10DE) return int(i); }
        return -1;
    }
    // dev nul : session sur la carte NVIDIA, images fournies par la mémoire.
    void open(ID3D11Device* dev, int w, int h, int fps, int kbps, Out out, const Hdr10* hdr = nullptr) {
        close(); hdr_ = hdr != nullptr; fmt_ = hdr_ ? NV_ENC_BUFFER_FORMAT_YUV420_10BIT : NV_ENC_BUFFER_FORMAT_NV12; if (hdr) { dark_ = {{13250, 34500}, {7500, 3000}, {34000, 16000}, {15635, 16450}, uint32_t(hdr->maxNits * 10000), uint32_t(hdr->minNits * 10000)}; light_ = {}; light_.maxContentLightLevel = uint16_t(hdr->maxCll); light_.maxPicAverageLightLevel = uint16_t(hdr->maxFall); }
        out_ = std::move(out); w_ = w; h_ = h; fps_ = fps;
        dll_ = LoadLibraryExW(L"nvEncodeAPI64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); if (!dll_) throw std::runtime_error("NVENC absent de ce PC");
        auto ver = reinterpret_cast<NVENCSTATUS(NVENCAPI*)(uint32_t*)>(GetProcAddress(dll_, "NvEncodeAPIGetMaxSupportedVersion")); auto mk = reinterpret_cast<NVENCSTATUS(NVENCAPI*)(NV_ENCODE_API_FUNCTION_LIST*)>(GetProcAddress(dll_, "NvEncodeAPICreateInstance"));
        uint32_t v = 0; if (!ver || !mk || ver(&v) != NV_ENC_SUCCESS || v < ((NVENCAPI_MAJOR_VERSION << 4) | NVENCAPI_MINOR_VERSION)) throw std::runtime_error("Pilote NVIDIA trop ancien pour NVENC");
        n_ = {NV_ENCODE_API_FUNCTION_LIST_VER}; ok(mk(&n_), "instance");
        if (dev) dev_ = dev; else { ComPtr<IDXGIFactory1> f; ComPtr<IDXGIAdapter1> a; hr(CreateDXGIFactory1(IID_PPV_ARGS(&f)), "DXGI"); const int i = adapter(); if (i < 0) throw std::runtime_error("Pas de carte NVIDIA"); hr(f->EnumAdapters1(UINT(i), &a), "carte"); hr(D3D11CreateDevice(a.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev_, nullptr, nullptr), "Direct3D sur la carte NVIDIA"); }
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS o{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER}; o.device = dev_.Get(); o.deviceType = NV_ENC_DEVICE_TYPE_DIRECTX; o.apiVersion = NVENCAPI_VERSION; ok(n_.nvEncOpenEncodeSessionEx(&o, &s_), "session");
        NV_ENC_PRESET_CONFIG pc{NV_ENC_PRESET_CONFIG_VER}; pc.presetCfg.version = NV_ENC_CONFIG_VER; ok(n_.nvEncGetEncodePresetConfigEx(s_, NV_ENC_CODEC_HEVC_GUID, NV_ENC_PRESET_P1_GUID, NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY, &pc), "préréglage");
        cfg_ = pc.presetCfg; cfg_.profileGUID = NV_ENC_HEVC_PROFILE_MAIN_GUID; cfg_.gopLength = NVENC_INFINITE_GOPLENGTH; cfg_.frameIntervalP = 1; auto& r = cfg_.rcParams; r.rateControlMode = NV_ENC_PARAMS_RC_CBR; r.zeroReorderDelay = 1; r.enableLookahead = 0; rate(kbps);
        auto& x = cfg_.encodeCodecConfig.hevcConfig; x.repeatSPSPPS = 1; x.idrPeriod = NVENC_INFINITE_GOPLENGTH; x.chromaFormatIDC = 1; auto& vui = x.hevcVUIParameters; vui.videoSignalTypePresentFlag = 1; vui.videoFormat = NV_ENC_VUI_VIDEO_FORMAT_UNSPECIFIED; vui.videoFullRangeFlag = 0; vui.colourDescriptionPresentFlag = 1; vui.colourPrimaries = NV_ENC_VUI_COLOR_PRIMARIES_BT709; vui.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC_BT709; vui.colourMatrix = NV_ENC_VUI_MATRIX_COEFFS_BT709;
        if (hdr) { cfg_.profileGUID = NV_ENC_HEVC_PROFILE_MAIN10_GUID; x.inputBitDepth = x.outputBitDepth = NV_ENC_BIT_DEPTH_10; x.outputMaxCll = x.outputMasteringDisplay = 1; vui.colourPrimaries = NV_ENC_VUI_COLOR_PRIMARIES_BT2020; vui.transferCharacteristics = NV_ENC_VUI_TRANSFER_CHARACTERISTIC_SMPTE2084; vui.colourMatrix = NV_ENC_VUI_MATRIX_COEFFS_BT2020_NCL; }
        ini_ = {NV_ENC_INITIALIZE_PARAMS_VER}; ini_.encodeGUID = NV_ENC_CODEC_HEVC_GUID; ini_.presetGUID = NV_ENC_PRESET_P1_GUID; ini_.tuningInfo = NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY; ini_.encodeWidth = ini_.darWidth = uint32_t(w); ini_.encodeHeight = ini_.darHeight = uint32_t(h); ini_.frameRateNum = uint32_t(fps); ini_.frameRateDen = 1; ini_.enablePTD = 1; ini_.encodeConfig = &cfg_; ok(n_.nvEncInitializeEncoder(s_, &ini_), "réglages");
        for (auto& b : bufs_) { NV_ENC_CREATE_BITSTREAM_BUFFER c{NV_ENC_CREATE_BITSTREAM_BUFFER_VER}; ok(n_.nvEncCreateBitstreamBuffer(s_, &c), "tampon"); b.bits = c.bitstreamBuffer; if (!dev) { NV_ENC_CREATE_INPUT_BUFFER i{NV_ENC_CREATE_INPUT_BUFFER_VER}; i.width = uint32_t(w); i.height = uint32_t(h); i.bufferFmt = fmt_; ok(n_.nvEncCreateInputBuffer(s_, &i), "tampon"); b.in = i.inputBuffer; } }
        stop_ = failed_ = false; busy_ = 0; th_ = std::thread([this] { loop(); });
    }
    void close() {
        { std::lock_guard<std::mutex> l(m_); stop_ = true; } cv_.notify_all(); if (th_.joinable()) th_.join();
        if (s_) { for (auto& r : regs_) n_.nvEncUnregisterResource(s_, r.second); for (auto& b : bufs_) { if (b.in) n_.nvEncDestroyInputBuffer(s_, b.in); if (b.bits) n_.nvEncDestroyBitstreamBuffer(s_, b.bits); b = Buf(); } n_.nvEncDestroyEncoder(s_); s_ = nullptr; }
        regs_.clear(); q_.clear(); dev_.Reset(); if (dll_) { FreeLibrary(dll_); dll_ = nullptr; }
    }
    bool failed() const { return failed_; }
    void bitrate(int kbps) { rate(kbps); NV_ENC_RECONFIGURE_PARAMS p{NV_ENC_RECONFIGURE_PARAMS_VER}; p.reInitEncodeParams = ini_; std::lock_guard<std::mutex> l(api_); if (n_.nvEncReconfigureEncoder(s_, &p) != NV_ENC_SUCCESS) failed_ = true; }
    bool wait(int ms) { std::unique_lock<std::mutex> l(m_); return cv_.wait_for(l, std::chrono::milliseconds(ms), [&] { return busy_ < 3 || stop_ || failed_; }) && busy_ < 3 && !failed_; }
    void texture(ID3D11Texture2D* t, int64_t tag, bool key) {
        auto& reg = regs_[t]; if (!reg) { NV_ENC_REGISTER_RESOURCE r{NV_ENC_REGISTER_RESOURCE_VER}; r.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_DIRECTX; r.resourceToRegister = t; r.width = uint32_t(w_); r.height = uint32_t(h_); r.bufferFormat = fmt_; r.bufferUsage = NV_ENC_INPUT_IMAGE; ok(n_.nvEncRegisterResource(s_, &r), "texture"); reg = r.registeredResource; }
        NV_ENC_MAP_INPUT_RESOURCE m{NV_ENC_MAP_INPUT_RESOURCE_VER}; m.registeredResource = reg; ok(n_.nvEncMapInputResource(s_, &m), "texture"); submit(m.mappedResource, uint32_t(w_) * (hdr_ ? 2 : 1), tag, key, m.mappedResource);
    }
    void memory(const uint8_t* p, size_t pitch, int64_t tag, bool key) {
        Buf& b = bufs_[next_ % kN]; NV_ENC_LOCK_INPUT_BUFFER l{NV_ENC_LOCK_INPUT_BUFFER_VER}; l.inputBuffer = b.in; ok(n_.nvEncLockInputBuffer(s_, &l), "tampon"); auto* d = static_cast<uint8_t*>(l.bufferDataPtr);
        for (int y = 0; y < h_ * 3 / 2; ++y) memcpy(d + size_t(y) * l.pitch, p + size_t(y) * pitch, size_t(w_) * (hdr_ ? 2 : 1));
        ok(n_.nvEncUnlockInputBuffer(s_, b.in), "tampon"); submit(b.in, l.pitch, tag, key, nullptr);
    }

private:
    static constexpr unsigned kN = 5;
    struct Buf { void* in = nullptr; void* bits = nullptr; }; struct Job { void* bits; void* mapped; int64_t tag; };
    void ok(NVENCSTATUS s, const char* w) { if (s != NV_ENC_SUCCESS) throw std::runtime_error(std::string("NVENC, ") + w + " : erreur " + std::to_string(int(s))); }
    void rate(int kbps) { auto& r = cfg_.rcParams; r.averageBitRate = r.maxBitRate = uint32_t(kbps) * 1000; r.vbvBufferSize = r.vbvInitialDelay = uint32_t(kbps) * 1000 / uint32_t(fps_) * 3 / 2; }
    void submit(void* in, uint32_t pitch, int64_t tag, bool key, void* mapped) {
        Buf& b = bufs_[next_++ % kN]; NV_ENC_PIC_PARAMS p{NV_ENC_PIC_PARAMS_VER}; p.inputWidth = uint32_t(w_); p.inputHeight = uint32_t(h_); p.inputPitch = pitch; p.inputBuffer = in; p.outputBitstream = b.bits; p.bufferFmt = fmt_; if (hdr_ && key) { p.codecPicParams.hevcPicParams.pMaxCll = &light_; p.codecPicParams.hevcPicParams.pMasteringDisplay = &dark_; } p.pictureStruct = NV_ENC_PIC_STRUCT_FRAME; p.inputTimeStamp = uint64_t(++stamp_); if (key) p.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR | NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
        { std::lock_guard<std::mutex> l(api_); ok(n_.nvEncEncodePicture(s_, &p), "encodage"); } { std::lock_guard<std::mutex> l(m_); q_.push_back({b.bits, mapped, tag}); ++busy_; } cv_.notify_all();
    }
    void loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        for (;;) {
            Job j; { std::unique_lock<std::mutex> l(m_); cv_.wait(l, [&] { return stop_ || !q_.empty(); }); if (q_.empty()) return; j = q_.front(); q_.pop_front(); }
            NV_ENC_LOCK_BITSTREAM b{NV_ENC_LOCK_BITSTREAM_VER}; b.outputBitstream = j.bits;
            if (n_.nvEncLockBitstream(s_, &b) == NV_ENC_SUCCESS) { if (!stop_) out_({static_cast<uint8_t*>(b.bitstreamBufferPtr), b.bitstreamSizeInBytes, j.tag, b.pictureType == NV_ENC_PIC_TYPE_IDR}); n_.nvEncUnlockBitstream(s_, j.bits); } else failed_ = true;
            if (j.mapped) n_.nvEncUnmapInputResource(s_, j.mapped);
            { std::lock_guard<std::mutex> l(m_); --busy_; } cv_.notify_all();
        }
    }
    bool hdr_ = false; NV_ENC_BUFFER_FORMAT fmt_ = NV_ENC_BUFFER_FORMAT_NV12; MASTERING_DISPLAY_INFO dark_{}; CONTENT_LIGHT_LEVEL light_{};
    Out out_; HMODULE dll_ = nullptr; NV_ENCODE_API_FUNCTION_LIST n_{}; void* s_ = nullptr; ComPtr<ID3D11Device> dev_; NV_ENC_CONFIG cfg_{}; NV_ENC_INITIALIZE_PARAMS ini_{}; Buf bufs_[kN]; std::map<ID3D11Texture2D*, void*> regs_; std::deque<Job> q_; std::mutex m_, api_; std::condition_variable cv_; std::thread th_; std::atomic<bool> stop_{false}, failed_{false}; int busy_ = 0, w_ = 0, h_ = 0, fps_ = 60; unsigned next_ = 0; int64_t stamp_ = 0;
};
