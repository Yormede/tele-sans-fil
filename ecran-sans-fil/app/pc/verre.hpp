// Panneaux en verre dessinés dans l'image du PC : flou, teinte, reflets et ombre. Tout le rendu du verre est ici,
// et nulle part ailleurs : pour un autre effet (réfraction…), remplacer le programme PS et les passes de flou.
// Mesures en unités 1080p, quelle que soit la définition envoyée.
#pragma once
#include "com.hpp"
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#pragma comment(lib, "d3d11")
#pragma comment(lib, "dxgi")
#pragma comment(lib, "d3dcompiler")
#pragma comment(lib, "ole32")

struct Couche {   // un panneau et ce qui est écrit dessus
    std::wstring nom, cle;            // nom : lequel ; cle : change dès que le contenu change
    float x = 0, y = 0, w = 0, h = 0, r = 0, flou = 55;
    int pw = 0, ph = 0; std::shared_ptr<std::vector<uint32_t>> px;   // texte et boutons, BGRA prémultiplié
};

class Verre {
public:
    void open(ID3D11Device* d, ID3D11DeviceContext* c, ID3D11Texture2D* image, bool hdr, float white) {
        close(); dev_ = d; ctx_ = c; D3D11_TEXTURE2D_DESC t; image->GetDesc(&t); W_ = float(t.Width); H_ = float(t.Height);
        hr(d->CreateShaderResourceView(image, nullptr, &src_), "verre"); hr(d->CreateRenderTargetView(image, nullptr, &out_), "verre");
        auto tex = [&](int i, UINT w, UINT h) { D3D11_TEXTURE2D_DESC x{}; x.Width = w; x.Height = h; x.MipLevels = x.ArraySize = 1; x.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; x.SampleDesc.Count = 1; x.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; ComPtr<ID3D11Texture2D> p; hr(d->CreateTexture2D(&x, nullptr, &p), "verre"); hr(d->CreateShaderResourceView(p.Get(), nullptr, &v_[i]), "verre"); hr(d->CreateRenderTargetView(p.Get(), nullptr, &t_[i]), "verre"); };
        tex(0, 960, 540); tex(1, 240, 136); tex(2, 240, 136);
        static const char* s = R"(
Texture2D t:register(t0);Texture2D b:register(t1);SamplerState s:register(s0);
cbuffer K:register(b0){float4 box;float4 a;float4 m;};   // box : x, y, largeur, hauteur ; a : rayon, opacité, unité, 0 ; m : pas du flou ou taille de l'image
struct V{float4 p:SV_Position;float2 u:TEXCOORD;};
V vs(uint i:SV_VertexID){V o;o.u=float2((i<<1)&2,i&2);o.p=float4(o.u*float2(2,-2)+float2(-1,1),0,1);return o;}
float3 lire(float3 c){
#ifdef BLANC
c=saturate(c/BLANC);c=c<=0.0031308?c*12.92:1.055*pow(c,1/2.4)-0.055;
#endif
return c;}
float3 ecrire(float3 c){
#ifdef BLANC
c=(c<=0.04045?c/12.92:pow((c+0.055)/1.055,2.4))*BLANC;
#endif
return c;}
float4 reduit(V v):SV_Target{float3 c=0;for(int y=0;y<2;++y)for(int x=0;x<2;++x)c+=lire(t.SampleLevel(s,v.u+(float2(x,y)-.5)*m.xy,0).rgb);return float4(c/4,1);}
float4 flou(V v):SV_Target{float3 c=0;float n=0;[loop]for(int i=-20;i<=20;++i){float k=exp(-.5*i*i/(m.z*m.z));c+=t.SampleLevel(s,v.u+i*m.xy,0).rgb*k;n+=k;}return float4(c/n,1);}
float bord(float2 p,float2 d,float r){float2 q=abs(p)-d+r;return length(max(q,0))+min(max(q.x,q.y),0)-r;}
float4 verre(V v):SV_Target{
 float u=a.z;float2 d=box.zw/2,p=v.p.xy/u-box.xy-d;float e=bord(p,d,a.x);
 float ombre=.28*(1-smoothstep(-30,58,bord(p-float2(0,21),d,a.x)));
 float dedans=saturate(.5-e*u);
 float3 f=b.SampleLevel(s,v.p.xy/m.xy,0).rgb;f=saturate(lerp(dot(f,float3(.2126,.7152,.0722)).xxx,f,1.7));
 float2 g=float2(.2588,.9659);float k=saturate(dot(p,g)/(d.x*2*g.x+d.y*2*g.y)+.5);
 float4 h=float4(1,1,1,1)*.2,q=float4(float3(20,22,24)/255*.34,.34),z=float4(float3(12,16,18)/255*.46,.46);
 float4 c=k<.4?lerp(h,q,k/.4):lerp(q,z,(k-.4)/.6);f=f*(1-c.a)+c.rgb;
 float2 n=normalize(float2(bord(p+float2(.5,0),d,a.x)-bord(p-float2(.5,0),d,a.x),bord(p+float2(0,.5),d,a.x)-bord(p-float2(0,.5),d,a.x))+1e-5);
 float l=.18*saturate(1.5+e)+(n.y<0?.75:.35)*n.y*n.y*saturate(1-abs(e+1.2)/1.2);
 f=lerp(f,1,saturate(l));
 float al=dedans+(1-dedans)*ombre;float3 o=(f*dedans+float3(0,12,10)/255*(1-dedans)*ombre)/max(al,1e-4);
 return float4(ecrire(o),al*a.y);}
float4 dessus(V v):SV_Target{float4 c=t.SampleLevel(s,v.u,0);c.rgb=ecrire(c.rgb/max(c.a,1e-4));c.a*=a.y;return c;})";
        const std::string bl = std::to_string(white / 80); const D3D_SHADER_MACRO m[] = {{hdr ? "BLANC" : nullptr, bl.c_str()}, {nullptr, nullptr}};
        auto make = [&](const char* n, const char* k) { ComPtr<ID3DBlob> o, e; if (FAILED(D3DCompile(s, strlen(s), nullptr, m, nullptr, n, k, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &o, &e))) throw std::runtime_error(std::string("verre : ") + (e ? static_cast<const char*>(e->GetBufferPointer()) : "")); return o; };
        auto o = make("vs", "vs_5_0"); hr(d->CreateVertexShader(o->GetBufferPointer(), o->GetBufferSize(), nullptr, &vs_), "verre"); const char* n[4] = {"reduit", "flou", "verre", "dessus"}; for (int i = 0; i < 4; ++i) { o = make(n[i], "ps_5_0"); hr(d->CreatePixelShader(o->GetBufferPointer(), o->GetBufferSize(), nullptr, &ps_[i]), "verre"); }
        D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX; hr(d->CreateSamplerState(&sd, &sam_), "verre");
        D3D11_BLEND_DESC bd{}; auto& r = bd.RenderTarget[0]; r.BlendEnable = TRUE; r.BlendOp = r.BlendOpAlpha = D3D11_BLEND_OP_ADD; r.SrcBlend = D3D11_BLEND_SRC_ALPHA; r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; r.SrcBlendAlpha = D3D11_BLEND_ZERO; r.DestBlendAlpha = D3D11_BLEND_ONE; r.RenderTargetWriteMask = 7; hr(d->CreateBlendState(&bd, &mix_), "verre");
        D3D11_BUFFER_DESC kd{48, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER}; hr(d->CreateBuffer(&kd, nullptr, &k_), "verre");
    }
    void close() { l_.clear(); src_.Reset(); out_.Reset(); for (auto& x : v_) x.Reset(); for (auto& x : t_) x.Reset(); for (auto& x : ps_) x.Reset(); vs_.Reset(); sam_.Reset(); mix_.Reset(); k_.Reset(); ctx_.Reset(); dev_.Reset(); }
    // Nouveau contenu. Ce qui disparaît s'efface en douceur, ce qui arrive aussi.
    void set(const std::vector<Couche>& c, int64_t now) {
        for (auto& o : l_) if (!o.out && std::none_of(c.begin(), c.end(), [&](const Couche& n) { return n.nom == o.c.nom; })) { o.out = true; o.at = now - int64_t(double(kFade) * (1 - alpha(o, now, false))); }
        for (auto& n : c) {
            auto i = std::find_if(l_.begin(), l_.end(), [&](const Une& o) { return o.c.nom == n.nom; });
            if (i == l_.end()) { l_.push_back({}); i = l_.end() - 1; i->at = now; } else if (i->out) { i->at = now - int64_t(double(kFade) * alpha(*i, now)); i->out = false; } else if (i->c.cle == n.cle) continue;
            if (i->c.cle != n.cle || !i->v) { i->v.Reset(); D3D11_TEXTURE2D_DESC d{}; d.Width = UINT(n.pw); d.Height = UINT(n.ph); d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_IMMUTABLE; d.BindFlags = D3D11_BIND_SHADER_RESOURCE; const D3D11_SUBRESOURCE_DATA sd{n.px->data(), UINT(n.pw) * 4, 0}; ComPtr<ID3D11Texture2D> t; if (SUCCEEDED(dev_->CreateTexture2D(&d, &sd, &t))) dev_->CreateShaderResourceView(t.Get(), nullptr, &i->v); }
            i->c = n; i->c.px.reset();
        }
        fresh_ = true;
    }
    bool wants(int64_t now) const { if (fresh_) return true; for (auto& o : l_) if (o.out || now - o.at < kFade + 40000) return true; return false; }   // il faut une nouvelle image
    void draw(int64_t now) {
        fresh_ = false; l_.erase(std::remove_if(l_.begin(), l_.end(), [&](const Une& o) { return o.out && now - o.at > kFade; }), l_.end()); if (l_.empty() || !vs_) return;
        ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx_->IASetInputLayout(nullptr); ctx_->VSSetShader(vs_.Get(), nullptr, 0); ID3D11SamplerState* s = sam_.Get(); ctx_->PSSetSamplers(0, 1, &s); ID3D11Buffer* k = k_.Get(); ctx_->PSSetConstantBuffers(0, 1, &k);
        const float u = H_ / 1080, sigma = l_.front().c.flou / 8 * .97f;
        pass(0, src_.Get(), t_[0].Get(), 960, 540, {2 / W_, 2 / H_, 0}); pass(0, v_[0].Get(), t_[1].Get(), 240, 136, {2 / 960.f, 2 / 540.f, 0});
        pass(1, v_[1].Get(), t_[2].Get(), 240, 136, {1 / 240.f, 0, sigma}); pass(1, v_[2].Get(), t_[1].Get(), 240, 136, {0, 1 / 136.f, sigma});
        ctx_->OMSetBlendState(mix_.Get(), nullptr, ~0u);
        for (auto& o : l_) {
            const Couche& c = o.c; const float al = alpha(o, now), g = 90; const float kk[12] = {c.x, c.y, c.w, c.h, c.r, al, u, 0, W_, H_, 0, 0}; ctx_->UpdateSubresource(k_.Get(), 0, nullptr, kk, 0, 0);
            ID3D11RenderTargetView* rt = out_.Get(); ID3D11ShaderResourceView* z[2] = {nullptr, v_[1].Get()}; ctx_->OMSetRenderTargets(1, &rt, nullptr); ctx_->PSSetShaderResources(0, 2, z);
            const float x0 = std::max(0.f, (c.x - g) * u), y0 = std::max(0.f, (c.y - g) * u), x1 = std::min(W_, (c.x + c.w + g) * u), y1 = std::min(H_, (c.y + c.h + g) * u); D3D11_VIEWPORT vp{x0, y0, x1 - x0, y1 - y0, 0, 1}; ctx_->RSSetViewports(1, &vp); ctx_->PSSetShader(ps_[2].Get(), nullptr, 0); ctx_->Draw(3, 0);
            if (o.v) { ID3D11ShaderResourceView* q = o.v.Get(); ctx_->PSSetShaderResources(0, 1, &q); vp = {std::round(c.x * u), std::round(c.y * u), float(c.pw), float(c.ph), 0, 1}; ctx_->RSSetViewports(1, &vp); ctx_->PSSetShader(ps_[3].Get(), nullptr, 0); ctx_->Draw(3, 0); }
        }
        clear();
    }

private:
    static constexpr int64_t kFade = 150000;
    struct Une { Couche c; ComPtr<ID3D11ShaderResourceView> v; int64_t at = 0; bool out = false; };
    static float alpha(const Une& o, int64_t now) { return alpha(o, now, o.out); }
    static float alpha(const Une& o, int64_t now, bool out) { const float x = std::clamp(float(now - o.at) / float(kFade), 0.f, 1.f); return out ? 1 - x : x; }
    void clear() { ID3D11ShaderResourceView* z[2]{}; ctx_->PSSetShaderResources(0, 2, z); ID3D11RenderTargetView* n = nullptr; ctx_->OMSetRenderTargets(1, &n, nullptr); }
    struct Pas { float x, y, s; };
    void pass(int p, ID3D11ShaderResourceView* in, ID3D11RenderTargetView* to, float w, float h, Pas q) {
        clear(); const float k[12] = {0, 0, 0, 0, 0, 0, 0, 0, q.x, q.y, q.s, 0}; ctx_->UpdateSubresource(k_.Get(), 0, nullptr, k, 0, 0); ctx_->OMSetBlendState(nullptr, nullptr, ~0u); ctx_->OMSetRenderTargets(1, &to, nullptr); D3D11_VIEWPORT vp{0, 0, w, h, 0, 1}; ctx_->RSSetViewports(1, &vp);
        ctx_->PSSetShaderResources(0, 1, &in); ctx_->PSSetShader(ps_[p].Get(), nullptr, 0); ctx_->Draw(3, 0);
    }
    std::vector<Une> l_; bool fresh_ = false; float W_ = 0, H_ = 0; ComPtr<ID3D11Device> dev_; ComPtr<ID3D11DeviceContext> ctx_; ComPtr<ID3D11ShaderResourceView> src_, v_[3]; ComPtr<ID3D11RenderTargetView> out_, t_[3];
    ComPtr<ID3D11VertexShader> vs_; ComPtr<ID3D11PixelShader> ps_[4]; ComPtr<ID3D11SamplerState> sam_; ComPtr<ID3D11BlendState> mix_; ComPtr<ID3D11Buffer> k_;
};
