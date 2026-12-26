// Capture d'un écran (avec le pointeur), conversion NV12 et encodage matériel basse latence.
// Media Foundation expose l'encodeur de chaque marque (NVENC, AMF, Quick Sync) par la même interface.
#pragma once
#include "com.hpp"
#include "amf.hpp"
#include "hdr.hpp"
#include "nvenc.hpp"
#include "verre.hpp"
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <codecapi.h>
#include <icodecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <atomic>
#include <algorithm>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <vector>
#pragma comment(lib, "gdi32")
#pragma comment(lib, "d3d11")
#pragma comment(lib, "dxgi")
#pragma comment(lib, "d3dcompiler")
#pragma comment(lib, "mfplat")
#pragma comment(lib, "mf")
#pragma comment(lib, "mfuuid")
#pragma comment(lib, "ole32")
#pragma comment(lib, "oleaut32")

struct Screen { std::wstring device; std::string gpu; int w = 0, h = 0; bool primary = false; };
inline std::vector<Screen> screens() {
    std::vector<Screen> v; ComPtr<IDXGIFactory1> f; if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) return v;
    ComPtr<IDXGIAdapter1> a; for (UINT i = 0; f->EnumAdapters1(i, &a) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 ad; a->GetDesc1(&ad); ComPtr<IDXGIOutput> o;
        for (UINT j = 0; a->EnumOutputs(j, &o) == S_OK; ++j) {
            DXGI_OUTPUT_DESC d; o->GetDesc(&d); if (!d.AttachedToDesktop) continue;
            const RECT& r = d.DesktopCoordinates; v.push_back({d.DeviceName, utf8(ad.Description), int(r.right - r.left), int(r.bottom - r.top), r.left == 0 && r.top == 0});
        }
    }
    return v;
}

class Capture {
public:
    enum class Got { New, Same, Lost };
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx; LUID luid{}; std::string gpu; int w = 0, h = 0; bool hdr = false, able = false /* l'écran du PC est en HDR */; Hdr10 light;   // hdr : image en scRGB linéaire sur 16 bits
    ID3D11Texture2D* image() const { return comp_.Get(); }

    void open(const std::wstring& device, bool wantHdr = false) {
        close();
        ComPtr<IDXGIFactory1> f; hr(CreateDXGIFactory1(IID_PPV_ARGS(&f)), "DXGI");
        ComPtr<IDXGIAdapter1> a; ComPtr<IDXGIOutput> o; ComPtr<IDXGIAdapter1> hitA; ComPtr<IDXGIOutput1> hitO;
        for (UINT i = 0; !hitO && f->EnumAdapters1(i, &a) == S_OK; ++i) for (UINT j = 0; !hitO && a->EnumOutputs(j, &o) == S_OK; ++j) { DXGI_OUTPUT_DESC d; o->GetDesc(&d); if (device == d.DeviceName) { hitA = a; hr(o.As(&hitO), "sortie"); } }
        if (!hitO) throw std::runtime_error("Écran introuvable");
        DXGI_ADAPTER_DESC1 ad; hitA->GetDesc1(&ad); luid = ad.AdapterLuid; gpu = utf8(ad.Description);
        hr(D3D11CreateDevice(hitA.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "Direct3D 11");
        ComPtr<ID3D11Multithread> mt; if (SUCCEEDED(ctx.As(&mt))) mt->SetMultithreadProtected(TRUE);
        { ComPtr<IDXGIOutput6> o6; DXGI_OUTPUT_DESC1 e{}; able = SUCCEEDED(hitO.As(&o6)) && SUCCEEDED(o6->GetDesc1(&e)) && e.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020; }
        if (wantHdr) {   // seulement si Windows a vraiment mis cet écran en HDR
            ComPtr<IDXGIOutput6> o6; DXGI_OUTPUT_DESC1 e{}; if (SUCCEEDED(hitO.As(&o6)) && SUCCEEDED(o6->GetDesc1(&e)) && e.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) {
                const DXGI_FORMAT f16 = DXGI_FORMAT_R16G16B16A16_FLOAT; if (SUCCEEDED(o6->DuplicateOutput1(dev.Get(), 0, 1, &f16, &dup_))) { DXGI_OUTDUPL_DESC d; dup_->GetDesc(&d); hdr = d.ModeDesc.Format == f16; if (!hdr) dup_.Reset(); else white_ = sdrWhite(device); } }
        }
        if (!hdr) hr(hitO->DuplicateOutput(dev.Get(), &dup_), "Capture de l'écran refusée par Windows");
        DXGI_OUTDUPL_DESC d; dup_->GetDesc(&d); w = int(d.ModeDesc.Width); h = int(d.ModeDesc.Height);
        D3D11_TEXTURE2D_DESC t{}; t.Width = UINT(w); t.Height = UINT(h); t.MipLevels = t.ArraySize = 1; t.Format = format(); t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        hr(dev->CreateTexture2D(&t, nullptr, &base_), "texture"); hr(dev->CreateTexture2D(&t, nullptr, &comp_), "texture"); hr(dev->CreateRenderTargetView(comp_.Get(), nullptr, &rtv_), "cible");
        shaders(); have_ = false; visible_ = false;
        try { glass_.open(dev.Get(), ctx.Get(), comp_.Get(), hdr, white_); glassOk_ = true; } catch (const std::exception&) { glass_.close(); }   // sans panneaux plutôt que sans image
    }
    // Image d'essai sur une carte donnée, sans écran branché : sert à vérifier chaque encodeur.
    void synthetic(UINT adapter, int width, int height, bool hdr10 = false) {
        close(); hdr = hdr10; ComPtr<IDXGIFactory1> f; ComPtr<IDXGIAdapter1> a; hr(CreateDXGIFactory1(IID_PPV_ARGS(&f)), "DXGI"); hr(f->EnumAdapters1(adapter, &a), "carte"); DXGI_ADAPTER_DESC1 ad; a->GetDesc1(&ad); luid = ad.AdapterLuid; gpu = utf8(ad.Description); w = width; h = height;
        hr(D3D11CreateDevice(a.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx), "Direct3D 11"); ComPtr<ID3D11Multithread> mt; if (SUCCEEDED(ctx.As(&mt))) mt->SetMultithreadProtected(TRUE);
        D3D11_TEXTURE2D_DESC t{}; t.Width = UINT(w); t.Height = UINT(h); t.MipLevels = t.ArraySize = 1; t.Format = format(); t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; hr(dev->CreateTexture2D(&t, nullptr, &comp_), "texture"); hr(dev->CreateRenderTargetView(comp_.Get(), nullptr, &rtv_), "cible");
    }
    // Mire HDR : gris de 0 à 1000 nits, couleurs BT.709 puis plus vives (P3), et un carré mobile.
    void paintHdr(int n) {
        ComPtr<ID3D11DeviceContext1> c1; if (FAILED(ctx.As(&c1))) return; const LONG s = w / 12; auto box = [&](LONG x, LONG y, LONG bw, LONG bh, float r, float g, float b) { const float k[4] = {r / 80, g / 80, b / 80, 1}; const D3D11_RECT q{x, y, x + bw, y + bh}; c1->ClearView(rtv_.Get(), k, &q, 1); };
        if (n % 60 == 0) { box(0, 0, w, h, 5, 5, 5); const float g[12] = {0, .1f, 1, 5, 20, 50, 100, 203, 400, 600, 800, 1000}; for (int i = 0; i < 12; ++i) box(i * s, 0, s, h / 4, g[i], g[i], g[i]);
            for (int v = 0; v < 2; ++v) { const float f = v ? 600.f : 200.f; const LONG y = h / 4 + v * h / 4; const float c[6][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1.225f, -.042f, -.0196f}, {-.225f, 1.042f, -.0786f}, {0, 0, 1.098f}}; for (int i = 0; i < 6; ++i) box(i * 2 * s, y, 2 * s, h / 4, c[i][0] * f, c[i][1] * f, c[i][2] * f); } }
        box(0, h * 3 / 4, w, h / 4, 5, 5, 5); box(LONG(n * 16 % (w - 300)), h * 3 / 4 + 60, 300, 300, 600, 500, 300);
    }
    void paint(int n) { if (hdr) { paintHdr(n); return; } ComPtr<ID3D11DeviceContext1> c1; if (FAILED(ctx.As(&c1))) return; for (int i = 0; i < 40; ++i) { const float k[4] = {float((i * 37 + n) % 255) / 255, float((i * 91) % 255) / 255, float((n * 3) % 255) / 255, 1}; const LONG x = LONG((i * 97 + n * 9) % w), y = LONG((i * 53) % h); D3D11_RECT r{x, y, x + 300, y + 200}; c1->ClearView(rtv_.Get(), k, &r, 1); } }
    void close() { hdr = false; able = glassOk_ = false; glass_.close(); dup_.Reset(); base_.Reset(); comp_.Reset(); rtv_.Reset(); cur_[0].Reset(); cur_[1].Reset(); ctx.Reset(); dev.Reset(); }

    // Attend un changement, au plus waitMs. captureUs : heure où Windows a présenté l'image.
    Got next(UINT waitMs, int64_t& captureUs) {
        DXGI_OUTDUPL_FRAME_INFO fi{}; ComPtr<IDXGIResource> r;
        const HRESULT x = dup_->AcquireNextFrame(waitMs, &fi, &r);
        if (x == DXGI_ERROR_WAIT_TIMEOUT) { if (!glassNew() || !have_) return Got::Same; captureUs = nowUs(); compose(); return Got::New; }
        if (FAILED(x)) return Got::Lost;
        bool changed = false; captureUs = nowUs();
        if (fi.LastPresentTime.QuadPart || !have_) {
            ComPtr<ID3D11Texture2D> t; if (SUCCEEDED(r.As(&t))) { ctx->CopyResource(base_.Get(), t.Get()); have_ = changed = true; }
            if (fi.LastPresentTime.QuadPart) captureUs = qpcToUs(fi.LastPresentTime.QuadPart);
        }
        if (fi.LastMouseUpdateTime.QuadPart) {
            if (fi.PointerShapeBufferSize) shape(fi.PointerShapeBufferSize);
            const bool v = fi.PointerPosition.Visible != 0;
            if (v != visible_ || (v && (fi.PointerPosition.Position.x != pos_.x || fi.PointerPosition.Position.y != pos_.y || fi.PointerShapeBufferSize))) { changed = true; if (!fi.LastPresentTime.QuadPart) captureUs = qpcToUs(fi.LastMouseUpdateTime.QuadPart); }
            visible_ = v; if (v) pos_ = fi.PointerPosition.Position;
        }
        dup_->ReleaseFrame();
        if (!(changed || glassNew()) || !have_) return Got::Same;
        compose(); return Got::New;
    }
    // Panneaux en verre écrits dans l'image. La télé n'a ainsi rien à dessiner par-dessus la vidéo.
    void panels(const std::vector<Couche>& c) { if (glassOk_) glass_.set(c, nowUs()); }

private:
    DXGI_FORMAT format() const { return hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM; }
    void compose() {
        ctx->CopyResource(comp_.Get(), base_.Get()); if (visible_) pointer(); if (glassOk_) glass_.draw(nowUs());
    }
    void quads(float x, float y, UINT qw, UINT qh) {
        ID3D11RenderTargetView* rt = rtv_.Get(); ctx->OMSetRenderTargets(1, &rt, nullptr); D3D11_VIEWPORT vp{x, y, float(qw), float(qh), 0, 1}; ctx->RSSetViewports(1, &vp);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->IASetInputLayout(nullptr); ctx->VSSetShader(vs_.Get(), nullptr, 0); ctx->PSSetShader(ps_.Get(), nullptr, 0); ID3D11SamplerState* s = sam_.Get(); ctx->PSSetSamplers(0, 1, &s);
    }
    void draw(ID3D11ShaderResourceView* v, int mix) { ctx->PSSetShaderResources(0, 1, &v); ctx->OMSetBlendState(mix_[mix].Get(), nullptr, ~0u); ctx->Draw(3, 0); }
    void done() { ID3D11RenderTargetView* rt = nullptr; ctx->OMSetRenderTargets(1, &rt, nullptr); }
    void shaders() {
        static const char* s = "Texture2D t:register(t0);SamplerState s:register(s0);struct V{float4 p:SV_Position;float2 u:TEXCOORD;};"
            "V vs(uint i:SV_VertexID){V o;o.u=float2((i<<1)&2,i&2);o.p=float4(o.u*float2(2,-2)+float2(-1,1),0,1);return o;}float4 ps(V v):SV_Target{float4 c=t.Sample(s,v.u);\n#ifdef BLANC\nc.rgb=(c.rgb<=0.04045?c.rgb/12.92:pow((c.rgb+0.055)/1.055,2.4))*BLANC;\n#endif\nreturn c;}";
        const std::string white = std::to_string(white_ / 80); const D3D_SHADER_MACRO m[] = {{hdr ? "BLANC" : nullptr, white.c_str()}, {nullptr, nullptr}};   // en HDR, le pointeur et les menus ont la luminosité du bureau normal
        ComPtr<ID3DBlob> a, b; hr(D3DCompile(s, strlen(s), nullptr, nullptr, nullptr, "vs", "vs_4_0", 0, 0, &a, nullptr), "vs"); hr(D3DCompile(s, strlen(s), nullptr, m, nullptr, "ps", "ps_4_0", 0, 0, &b, nullptr), "ps");
        hr(dev->CreateVertexShader(a->GetBufferPointer(), a->GetBufferSize(), nullptr, &vs_), "vs"); hr(dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ps_), "ps");
        D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX; hr(dev->CreateSamplerState(&sd, &sam_), "sampler");
        D3D11_BLEND_DESC bd{}; auto& t = bd.RenderTarget[0]; t.BlendEnable = TRUE; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.SrcBlendAlpha = D3D11_BLEND_ZERO; t.DestBlendAlpha = D3D11_BLEND_ONE; t.RenderTargetWriteMask = 7;
        t.SrcBlend = D3D11_BLEND_SRC_ALPHA; t.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; hr(dev->CreateBlendState(&bd, &mix_[0]), "blend");
        t.SrcBlend = D3D11_BLEND_INV_DEST_COLOR; t.DestBlend = D3D11_BLEND_INV_SRC_COLOR; hr(dev->CreateBlendState(&bd, &mix_[1]), "blend");   // pixels qui inversent le fond
    }
    void shape(UINT n) {
        std::vector<uint8_t> b(n); DXGI_OUTDUPL_POINTER_SHAPE_INFO si{}; UINT need = 0; if (FAILED(dup_->GetFramePointerShape(n, b.data(), &need, &si))) return;
        const bool mono = si.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME; const UINT cw = si.Width, ch = mono ? si.Height / 2 : si.Height; if (!cw || !ch) return;
        std::vector<uint32_t> over(size_t(cw) * ch), inv(size_t(cw) * ch); bool anyInv = false;
        for (UINT y = 0; y < ch; ++y) for (UINT x = 0; x < cw; ++x) {
            uint32_t &o = over[size_t(y) * cw + x], &i = inv[size_t(y) * cw + x];
            if (mono) { const uint8_t m = uint8_t(0x80 >> (x & 7)); const bool a = b[y * si.Pitch + x / 8] & m, xr = b[(y + ch) * si.Pitch + x / 8] & m; if (!a) o = xr ? 0xffffffff : 0xff000000; else if (xr) { i = 0xffffffff; anyInv = true; } }
            else { const uint32_t c = *reinterpret_cast<uint32_t*>(&b[y * si.Pitch + x * 4]); if (si.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_COLOR) o = c; else if (!(c >> 24)) o = c | 0xff000000; else if (c & 0xffffff) { i = c; anyInv = true; } }
        }
        for (int k = 0; k < 2; ++k) {
            cur_[k].Reset(); if (k && !anyInv) break;
            D3D11_TEXTURE2D_DESC t{}; t.Width = cw; t.Height = ch; t.MipLevels = t.ArraySize = 1; t.Format = DXGI_FORMAT_B8G8R8A8_UNORM; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA d{k ? inv.data() : over.data(), cw * 4, 0}; ComPtr<ID3D11Texture2D> x; if (SUCCEEDED(dev->CreateTexture2D(&t, &d, &x))) dev->CreateShaderResourceView(x.Get(), nullptr, &cur_[k]);
        }
        cw_ = cw; ch_ = ch;
    }
    void pointer() { quads(float(pos_.x), float(pos_.y), cw_, ch_); for (int k = 0; k < 2; ++k) if (cur_[k]) draw(cur_[k].Get(), hdr ? 0 : k); done(); }
    ComPtr<IDXGIOutputDuplication> dup_; ComPtr<ID3D11Texture2D> base_, comp_; ComPtr<ID3D11RenderTargetView> rtv_; ComPtr<ID3D11ShaderResourceView> cur_[2]; ComPtr<ID3D11BlendState> mix_[2];
    ComPtr<ID3D11VertexShader> vs_; ComPtr<ID3D11PixelShader> ps_; ComPtr<ID3D11SamplerState> sam_; POINT pos_{}; UINT cw_ = 0, ch_ = 0; bool visible_ = false, have_ = false;
    float white_ = 200; Verre glass_; bool glassOk_ = false; bool glassNew() const { return glassOk_ && glass_.wants(nowUs()); }
};

struct Encoded { const uint8_t* data; size_t size; int64_t captureUs, startUs; bool key; };
class Encoder {
public:
    using Out = std::function<void(const Encoded&)>;
    enum class Path { Media, Amd, Nvidia, Software }; Path path = Path::Media; bool hevc = true, hardware = true; std::string name, notes, choice; int w = 0, h = 0;
    ~Encoder() { close(); }

    // Choix automatique : chaque voie matérielle est chronométrée sur quelques images, la plus rapide est gardée.
    void openBest(Capture& c, int width, int height, int fps, int kbps, bool allowNvidia, Out out) {
        static std::mutex cm; static std::map<std::string, Path> known; const std::string id = c.gpu + std::to_string(width) + "x" + std::to_string(height) + (allowNvidia ? "n" : "") + (c.hdr ? "hdr" : ""); Path best = Path::Media; bool have = false;
        { std::lock_guard<std::mutex> l(cm); auto i = known.find(id); if (i != known.end()) { best = i->second; have = true; } }
        const bool amd = Amf::supports(c.luid), nv = allowNvidia && Nvenc::adapter() >= 0;
        if (!have && (amd || nv)) {
            double bestT = 1e9; choice = "voies mesurées :";
            for (Path p : {Path::Media, Path::Amd, Path::Nvidia}) { if ((p == Path::Media && c.hdr) || (p == Path::Amd && !amd) || (p == Path::Nvidia && !nv)) continue; const double t = trial(c, width, height, fps, kbps, p); char n[64]; std::snprintf(n, sizeof n, " %s %.1f ms", p == Path::Media ? "Windows" : p == Path::Amd ? "AMD" : "NVIDIA", t / 1000); choice += n; if (t < bestT * (p == Path::Nvidia ? 0.85 : 1)) { bestT = t; best = p; } }
            std::lock_guard<std::mutex> l(cm); known[id] = best;
        }
        if (c.hdr && best == Path::Media) throw NoHdr();
        open(c, width, height, fps, kbps, std::move(out), best);
    }
    struct NoHdr : std::runtime_error { NoHdr() : std::runtime_error("Aucun encodeur HDR10 sur ce PC") {} };   // à refaire en image normale
    double trial(Capture& c, int width, int height, int fps, int kbps, Path p) {
        std::mutex m; std::vector<double> t; notes.clear();
        try { close(); fps_ = fps; prepare(c, width, height, p, [&](const Encoded& e) { std::lock_guard<std::mutex> l(m); t.push_back(double(nowUs() - e.startUs)); }); if (!start(c, kbps)) return 1e9; for (int i = 0; i < 36; ++i) { encode(nowUs(), i == 0, 40); Sleep(12); } Sleep(60); } catch (const std::exception& e) { notes += std::string(e.what()) + "\n"; close(); return 1e9; }
        close(); if (t.size() < 26) return 1e9; t.erase(t.begin(), t.begin() + 14);   // les premières images mesurent la mise en route
        std::sort(t.begin(), t.end()); return t[t.size() / 2];
    }
    void open(Capture& c, int width, int height, int fps, int kbps, Out out, Path first = Path::Media) {
        if (first == Path::Nvidia || first == Path::Amd) try { close(); fps_ = fps; prepare(c, width, height, first, out); if (start(c, kbps)) return; } catch (const std::exception& e) { notes += std::string(e.what()) + "\n"; }
        if (c.hdr) throw NoHdr();
        path = Path::Media; close(); out_ = std::move(out); ctx_ = c.ctx; dev_ = c.dev; fps_ = fps;
        std::string why;
        for (int k = 0; k < 3; ++k) {
            hevc = k == 0; hardware = k < 2; path = hardware ? Path::Media : Path::Software; w = width & ~1; h = height & ~1;
            if (!hardware && h > 1080) { w = (w * 1080 / h) & ~1; h = 1080; }      // l'encodeur logiciel ne suit pas en 4K
            try { if (start(c, kbps)) return; } catch (const std::exception& e) { why = e.what(); notes += (hevc ? "HEVC : " : "H.264 : ") + why + "\n"; }
            close();
        }
        throw std::runtime_error("Aucun encodeur vidéo utilisable. " + why);
    }
    void close() {
        nv_.close(); amd_.close(); stop_ = true; { std::lock_guard<std::mutex> l(m_); } cv_.notify_all();
        if (mft_) mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        if (act_) act_->ShutdownObject();
        if (events_.joinable()) events_.join();
        gen_.Reset(); api_.Reset(); mft_.Reset(); act_.Reset(); mgr_.Reset(); vp_.Reset(); en_.Reset(); vctx_.Reset(); vdev_.Reset(); in_.Reset(); stage_.Reset();
        for (auto& t : ring_) t = Slot(); need_ = 0; started_.clear(); header_.clear(); stop_ = false; failed_ = false;
    }
    bool failed() const { return failed_ || nv_.failed() || amd_.failed(); }
    bool idle() { std::lock_guard<std::mutex> l(m_); return started_.empty(); }   // rien en cours d'encodage
    void bitrate(int kbps) { if (path == Path::Nvidia) { nv_.bitrate(kbps); return; } if (path == Path::Amd) { amd_.bitrate(kbps); return; } set(CODECAPI_AVEncCommonMeanBitRate, uint32_t(kbps) * 1000u); set(CODECAPI_AVEncCommonBufferSize, uint32_t(kbps) * 1000u / uint32_t(fps_) * 3 / 2); }

    // false : encodeur encore occupé, l'image est sautée.
    bool encode(int64_t captureUs, bool key, int waitMs) {
        const bool nv = path == Path::Nvidia; const bool amd = path == Path::Amd; if ((nv && !nv_.wait(waitMs)) || (amd && !amd_.wait(waitMs))) return false;
        if (hardware && !nv && !amd) { std::unique_lock<std::mutex> l(m_); if (!cv_.wait_for(l, std::chrono::milliseconds(waitMs), [&] { return need_ > 0 || stop_ || failed_; }) || need_ <= 0) return false; --need_; }
        const int64_t t0 = nowUs(); Slot& s = ring_[next_++ % kRing];
        if (hdr_) p010_.run(ctx_.Get(), s.hdr, dest_);
        else { D3D11_VIDEO_PROCESSOR_STREAM st{}; st.Enable = TRUE; st.pInputSurface = in_.Get(); hr(vctx_->VideoProcessorBlt(vp_.Get(), s.view.Get(), 0, 1, &st), "conversion NV12"); }
        if (amd) { ctx_->Flush(); amd_.texture(s.tex.Get(), remember(captureUs, t0), key); return true; }
        if (nv) {
            const int64_t tag = remember(captureUs, t0);
            if (sameGpu_) { ctx_->Flush(); nv_.texture(s.tex.Get(), tag, key); }
            else { ctx_->CopyResource(stage_.Get(), s.tex.Get()); D3D11_MAPPED_SUBRESOURCE m; hr(ctx_->Map(stage_.Get(), 0, D3D11_MAP_READ, 0, &m), "lecture"); const int64_t a = nowUs(); nv_.memory(static_cast<uint8_t*>(m.pData), m.RowPitch, tag, key); ctx_->Unmap(stage_.Get(), 0); convertUs = a - t0; copyUs = nowUs() - a; }
            return true;
        }
        ComPtr<IMFMediaBuffer> b; ComPtr<IMFSample> smp;
        if (hardware) { hr(MFCreateDXGISurfaceBuffer(__uuidof(ID3D11Texture2D), s.tex.Get(), 0, FALSE, &b), "tampon"); ComPtr<IMF2DBuffer> d2; DWORD n = 0; if (SUCCEEDED(b.As(&d2))) d2->GetContiguousLength(&n); b->SetCurrentLength(n); }
        else {
            ctx_->CopyResource(stage_.Get(), s.tex.Get()); D3D11_MAPPED_SUBRESOURCE m; hr(ctx_->Map(stage_.Get(), 0, D3D11_MAP_READ, 0, &m), "lecture");
            const DWORD n = DWORD(w * h * 3 / 2); hr(MFCreateMemoryBuffer(n, &b), "tampon"); BYTE* p; b->Lock(&p, nullptr, nullptr);
            for (int y = 0; y < h * 3 / 2; ++y) memcpy(p + size_t(y) * w, static_cast<uint8_t*>(m.pData) + size_t(y) * m.RowPitch, size_t(w));
            b->Unlock(); b->SetCurrentLength(n); ctx_->Unmap(stage_.Get(), 0);
        }
        hr(MFCreateSample(&smp), "échantillon"); smp->AddBuffer(b.Get());
        const int64_t t = ++stamp_ * 10000000 / fps_; smp->SetSampleTime(t); smp->SetSampleDuration(10000000 / fps_);   // heure fictive régulière, la vraie est gardée à part
        { std::lock_guard<std::mutex> l(m_); started_[t] = {captureUs, t0}; if (started_.size() > 64) started_.erase(started_.begin()); }
        if (key) set(CODECAPI_AVEncVideoForceKeyFrame, 1u);
        hr(mft_->ProcessInput(0, smp.Get(), 0), "encodage");
        if (!hardware) while (pull()) {}
        return true;
    }

    int64_t convertUs = 0, copyUs = 0;   // copie entre cartes, dernière image

private:
    static constexpr int kRing = 8;
    struct Slot { ComPtr<ID3D11Texture2D> tex; ComPtr<ID3D11VideoProcessorOutputView> view; ToP010::Views hdr; };
    bool set(const GUID& g, uint32_t v) { if (!api_) return false; VARIANT x; VariantInit(&x); x.vt = VT_UI4; x.ulVal = v; return SUCCEEDED(api_->SetValue(&g, &x)); }
    bool set(const GUID& g, bool v) { if (!api_) return false; VARIANT x; VariantInit(&x); x.vt = VT_BOOL; x.boolVal = v ? VARIANT_TRUE : VARIANT_FALSE; return SUCCEEDED(api_->SetValue(&g, &x)); }

    int64_t remember(int64_t captureUs, int64_t startUs) { const int64_t tag = ++stamp_; std::lock_guard<std::mutex> l(m_); started_[tag] = {captureUs, startUs}; if (started_.size() > 64) started_.erase(started_.begin()); return tag; }
    void deliver(const uint8_t* d, size_t n, int64_t tag, bool key) { std::pair<int64_t, int64_t> x{nowUs(), nowUs()}; { std::lock_guard<std::mutex> l(m_); auto k = started_.find(tag); if (k != started_.end()) { x = k->second; started_.erase(started_.begin(), std::next(k)); } } out_({d, n, x.first, x.second, key}); }
    void prepare(Capture& c, int width, int height, Path p, Out out) { path = p; hevc = hardware = true; out_ = std::move(out); ctx_ = c.ctx; dev_ = c.dev; w = width & ~1; h = height & ~1; }
    bool start(Capture& c, int kbps) {
        if (path == Path::Amd) { name = "AMF direct, " + c.gpu; converter(c); amd_.open(c.dev.Get(), w, h, fps_, kbps, false, [this](const Amf::Packet& p) { deliver(p.data, p.size, p.tag, p.key); }, hdr_ ? &c.light : nullptr); return true; }
        if (path == Path::Nvidia) {
            DXGI_ADAPTER_DESC1 ad{}; ComPtr<IDXGIFactory1> f; ComPtr<IDXGIAdapter1> a; const int i = Nvenc::adapter(); if (i < 0) return false;
            hr(CreateDXGIFactory1(IID_PPV_ARGS(&f)), "DXGI"); hr(f->EnumAdapters1(UINT(i), &a), "carte"); a->GetDesc1(&ad); sameGpu_ = !memcmp(&ad.AdapterLuid, &c.luid, sizeof c.luid); name = "NVENC direct, " + utf8(ad.Description) + (sameGpu_ ? "" : ", copie entre cartes");
            converter(c); nv_.open(sameGpu_ ? c.dev.Get() : nullptr, w, h, fps_, kbps, [this](const Nvenc::Packet& p) { deliver(p.data, p.size, p.tag, p.key); }, hdr_ ? &c.light : nullptr);
            return true;
        }
        const GUID sub = hevc ? MFVideoFormat_HEVC : MFVideoFormat_H264; MFT_REGISTER_TYPE_INFO oi{MFMediaType_Video, sub};
        ComPtr<IMFAttributes> at; hr(MFCreateAttributes(&at, 1), "attributs"); if (hardware) at->SetBlob(MFT_ENUM_ADAPTER_LUID, reinterpret_cast<const UINT8*>(&c.luid), sizeof c.luid);
        IMFActivate** list = nullptr; UINT32 n = 0; hr(MFTEnum2(MFT_CATEGORY_VIDEO_ENCODER, (hardware ? MFT_ENUM_FLAG_HARDWARE : MFT_ENUM_FLAG_SYNCMFT) | MFT_ENUM_FLAG_SORTANDFILTER, nullptr, &oi, hardware ? at.Get() : nullptr, &list, &n), "liste des encodeurs");
        if (n) act_ = list[0];
        for (UINT32 i = 0; i < n; ++i) list[i]->Release();
        CoTaskMemFree(list); if (!n) throw std::runtime_error("aucun encodeur matériel déclaré par le pilote");
        wchar_t* fn = nullptr; UINT32 fl = 0; if (SUCCEEDED(act_->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &fn, &fl))) { name = utf8(fn); CoTaskMemFree(fn); }
        if (hardware) act_->SetBlob(MFT_ENUM_ADAPTER_LUID, reinterpret_cast<const UINT8*>(&c.luid), sizeof c.luid);
        hr(act_->ActivateObject(IID_PPV_ARGS(&mft_)), "activation de l'encodeur"); mft_.As(&api_);
        ComPtr<IMFAttributes> ma;
        if (hardware) {
            hr(mft_->GetAttributes(&ma), "attributs"); ma->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE); ma->SetUINT32(MF_LOW_LATENCY, TRUE);
            UINT tok = 0; hr(MFCreateDXGIDeviceManager(&tok, &mgr_), "gestionnaire D3D"); hr(mgr_->ResetDevice(dev_.Get(), tok), "gestionnaire D3D"); hr(mft_->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, ULONG_PTR(mgr_.Get())), "liaison D3D");
        }
        set(CODECAPI_AVEncCommonRateControlMode, uint32_t(eAVEncCommonRateControlMode_CBR)); set(CODECAPI_AVLowLatencyMode, true); set(CODECAPI_AVEncMPVDefaultBPictureCount, 0u); set(CODECAPI_AVEncMPVGOPSize, 0x7fffffffu >> 8); set(CODECAPI_AVEncCommonQualityVsSpeed, 33u); bitrate(kbps);
        auto type = [&](const GUID& s) { ComPtr<IMFMediaType> t; hr(MFCreateMediaType(&t), "type"); t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); t->SetGUID(MF_MT_SUBTYPE, s); MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, UINT32(w), UINT32(h)); MFSetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, UINT32(fps_), 1); MFSetAttributeRatio(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1); t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235); t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709); t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709); t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709); return t; };
        auto ot = type(sub); ot->SetUINT32(MF_MT_AVG_BITRATE, UINT32(kbps) * 1000); if (!hevc) ot->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High); else ot->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH265VProfile_Main_420_8);
        hr(mft_->SetOutputType(0, ot.Get(), 0), "format de sortie refusé"); auto it = type(MFVideoFormat_NV12); it->SetUINT32(MF_MT_DEFAULT_STRIDE, UINT32(w)); hr(mft_->SetInputType(0, it.Get(), 0), "format d'entrée refusé");
        set(CODECAPI_AVLowLatencyMode, true); bitrate(kbps);
        converter(c);
        ComPtr<IMFMediaType> cur; UINT8* sh = nullptr; UINT32 sn = 0; if (SUCCEEDED(mft_->GetOutputCurrentType(0, &cur)) && SUCCEEDED(cur->GetAllocatedBlob(MF_MT_MPEG_SEQUENCE_HEADER, &sh, &sn))) { header_.assign(sh, sh + sn); CoTaskMemFree(sh); }
        if (hardware) hr(mft_.As(&gen_), "événements");
        hr(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0), "démarrage"); hr(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0), "démarrage");
        if (hardware) events_ = std::thread([this] { loop(); });
        return true;
    }
    void converter(Capture& c) {
        // Garder les proportions : bandes noires si l'écran n'est pas en 16:9.
        const double k = std::min(double(w) / c.w, double(h) / c.h); const LONG dw = LONG(c.w * k) & ~1, dh = LONG(c.h * k) & ~1; const RECT r{((w - dw) / 2) & ~1, ((h - dh) / 2) & ~1, (((w - dw) / 2) & ~1) + dw, (((h - dh) / 2) & ~1) + dh}; dest_ = r;
        hdr_ = c.hdr; if (hdr_) p010_.open(dev_.Get(), c.image());
        hr(dev_.As(&vdev_), "vidéo D3D"); hr(ctx_.As(&vctx_), "vidéo D3D"); D3D11_VIDEO_PROCESSOR_CONTENT_DESC d{}; d.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE; d.InputWidth = UINT(c.w); d.InputHeight = UINT(c.h); d.OutputWidth = UINT(w); d.OutputHeight = UINT(h); d.InputFrameRate = d.OutputFrameRate = {UINT(fps_), 1}; d.Usage = D3D11_VIDEO_USAGE_OPTIMAL_SPEED;
        hr(vdev_->CreateVideoProcessorEnumerator(&d, &en_), "conversion"); hr(vdev_->CreateVideoProcessor(en_.Get(), 0, &vp_), "conversion");
        ComPtr<ID3D11VideoContext1> v1; if (SUCCEEDED(vctx_.As(&v1))) { v1->VideoProcessorSetStreamColorSpace1(vp_.Get(), 0, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709); v1->VideoProcessorSetOutputColorSpace1(vp_.Get(), DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709); }
        vctx_->VideoProcessorSetStreamAutoProcessingMode(vp_.Get(), 0, FALSE);
        vctx_->VideoProcessorSetStreamDestRect(vp_.Get(), 0, TRUE, &r);
        D3D11_VIDEO_COLOR bl{}; bl.YCbCr = {16 / 255.f, .5f, .5f, 1}; vctx_->VideoProcessorSetOutputBackgroundColor(vp_.Get(), TRUE, &bl);
        if (!hdr_) { D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC iv{}; iv.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D; hr(vdev_->CreateVideoProcessorInputView(c.image(), en_.Get(), &iv, &in_), "vue d'entrée"); }
        D3D11_TEXTURE2D_DESC t{}; t.Width = UINT(w); t.Height = UINT(h); t.MipLevels = t.ArraySize = 1; t.Format = hdr_ ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_RENDER_TARGET | (hardware && path != Path::Nvidia ? D3D11_BIND_VIDEO_ENCODER : 0);
        for (auto& s : ring_) { if (FAILED(dev_->CreateTexture2D(&t, nullptr, &s.tex))) { t.BindFlags = D3D11_BIND_RENDER_TARGET; hr(dev_->CreateTexture2D(&t, nullptr, &s.tex), "texture NV12"); } if (hdr_) { s.hdr = ToP010::views(dev_.Get(), s.tex.Get()); continue; } D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ov{}; ov.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D; hr(vdev_->CreateVideoProcessorOutputView(s.tex.Get(), en_.Get(), &ov, &s.view), "vue de sortie"); }
        if (!hardware || (path == Path::Nvidia && !sameGpu_)) { t.BindFlags = 0; t.Usage = D3D11_USAGE_STAGING; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ; hr(dev_->CreateTexture2D(&t, nullptr, &stage_), "texture de lecture"); }
    }
    void loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        while (!stop_) {
            ComPtr<IMFMediaEvent> e; if (FAILED(gen_->GetEvent(0, &e))) break;
            MediaEventType t = MEUnknown; e->GetType(&t);
            if (t == METransformNeedInput) { { std::lock_guard<std::mutex> l(m_); ++need_; } cv_.notify_all(); }
            else if (t == METransformHaveOutput) pull();
            else if (t == MEError) { failed_ = true; cv_.notify_all(); }
        }
    }
    bool pull() {
        MFT_OUTPUT_STREAM_INFO si{}; mft_->GetOutputStreamInfo(0, &si); MFT_OUTPUT_DATA_BUFFER o{}; ComPtr<IMFSample> own;
        if (!(si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES))) { ComPtr<IMFMediaBuffer> b; MFCreateSample(&own); MFCreateMemoryBuffer(std::max<DWORD>(si.cbSize, 4 << 20), &b); own->AddBuffer(b.Get()); o.pSample = own.Get(); }
        DWORD st = 0; const HRESULT r = mft_->ProcessOutput(0, 1, &o, &st); if (o.pEvents) o.pEvents->Release();
        if (r == MF_E_TRANSFORM_STREAM_CHANGE) { ComPtr<IMFMediaType> t; if (SUCCEEDED(mft_->GetOutputAvailableType(0, 0, &t))) mft_->SetOutputType(0, t.Get(), 0); return true; }
        if (FAILED(r)) { if (r != MF_E_TRANSFORM_NEED_MORE_INPUT && !stop_) failed_ = true; return false; }
        ComPtr<IMFSample> s; if (own) s = own; else s.Attach(o.pSample);
        LONGLONG t = 0; s->GetSampleTime(&t); UINT32 key = 0; s->GetUINT32(MFSampleExtension_CleanPoint, &key); ComPtr<IMFMediaBuffer> b; BYTE* p; DWORD n = 0; if (FAILED(s->ConvertToContiguousBuffer(&b)) || FAILED(b->Lock(&p, nullptr, &n))) return true;
        std::pair<int64_t, int64_t> w0{nowUs(), nowUs()}; { std::lock_guard<std::mutex> l(m_); auto i = started_.find(t); if (i != started_.end()) { w0 = i->second; started_.erase(started_.begin(), std::next(i)); } }
        if (key && !header_.empty() && !hasParams(p, n)) { std::vector<uint8_t> v(header_); v.insert(v.end(), p, p + n); out_({v.data(), v.size(), w0.first, w0.second, true}); } else out_({p, n, w0.first, w0.second, key != 0});
        b->Unlock(); return true;
    }
    bool hasParams(const uint8_t* p, size_t n) const { for (size_t i = 0; i + 4 < n && i < 400; ++i) if (!p[i] && !p[i + 1] && p[i + 2] == 1) { const int t = hevc ? (p[i + 3] >> 1) & 63 : p[i + 3] & 31; if (t == (hevc ? 33 : 7)) return true; } return false; }

    bool hdr_ = false; RECT dest_{}; ToP010 p010_;
    Nvenc nv_; Amf amd_; bool sameGpu_ = false; Out out_; ComPtr<ID3D11Device> dev_; ComPtr<ID3D11DeviceContext> ctx_; ComPtr<IMFActivate> act_; ComPtr<IMFTransform> mft_; ComPtr<ICodecAPI> api_; ComPtr<IMFMediaEventGenerator> gen_; ComPtr<IMFDXGIDeviceManager> mgr_;
    ComPtr<ID3D11VideoDevice> vdev_; ComPtr<ID3D11VideoContext> vctx_; ComPtr<ID3D11VideoProcessorEnumerator> en_; ComPtr<ID3D11VideoProcessor> vp_; ComPtr<ID3D11VideoProcessorInputView> in_; ComPtr<ID3D11Texture2D> stage_; Slot ring_[kRing];
    std::mutex m_; std::condition_variable cv_; int need_ = 0; std::atomic<bool> stop_{false}, failed_{false}; std::thread events_; std::map<int64_t, std::pair<int64_t, int64_t>> started_; std::vector<uint8_t> header_; int64_t stamp_ = 0; unsigned next_ = 0; int fps_ = 60;
};
