// Image HDR de Windows (scRGB linéaire, 1,0 = 80 nits) vers HDR10 : BT.2020, courbe PQ, 10 bits, 4:2:0 (P010).
// Fait par un petit programme sur la carte graphique : même résultat sur toutes les marques, sans retouche du pilote.
#pragma once
#include "com.hpp"
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <cstring>
#include <string>
#include <vector>

struct Hdr10 { float maxNits = 1000, minNits = 0.005f; int maxCll = 1000, maxFall = 400; };   // écran de référence annoncé à la télé : P3, blanc D65

// Luminance, en nits, du blanc du bureau normal quand le HDR de Windows est actif.
inline float sdrWhite(const std::wstring& device) {
    UINT32 np = 0, nm = 0; if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm)) return 200; std::vector<DISPLAYCONFIG_PATH_INFO> p(np); std::vector<DISPLAYCONFIG_MODE_INFO> m(nm); if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, p.data(), &nm, m.data(), nullptr)) return 200;
    for (UINT32 i = 0; i < np; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME n{}; n.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof n, p[i].sourceInfo.adapterId, p[i].sourceInfo.id}; if (DisplayConfigGetDeviceInfo(&n.header) || device != n.viewGdiDeviceName) continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL w{}; w.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof w, p[i].targetInfo.adapterId, p[i].targetInfo.id}; if (!DisplayConfigGetDeviceInfo(&w.header) && w.SDRWhiteLevel) return float(w.SDRWhiteLevel) * 80 / 1000;
    }
    return 200;
}

class ToP010 {
public:
    void open(ID3D11Device* dev, ID3D11Texture2D* src) {
        static const char* s = R"(
Texture2D t:register(t0);SamplerState s:register(s0);cbuffer K:register(b0){float2 px;float2 pad;};struct V{float4 p:SV_Position;float2 u:TEXCOORD;};
V vs(uint i:SV_VertexID){V o;o.u=float2((i<<1)&2,i&2);o.p=float4(o.u*float2(2,-2)+float2(-1,1),0,1);return o;}
float3 pq(float2 u){float3 c=t.SampleLevel(s,u,0).rgb*0.008;
 c=float3(dot(c,float3(0.627403896,0.329283038,0.043313066)),dot(c,float3(0.069097289,0.919540395,0.011362316)),dot(c,float3(0.016391439,0.088013308,0.895595253)));
 c=pow(saturate(c),0.1593017578125);return pow((0.8359375+18.8515625*c)/(1+18.6875*c),78.84375);}
float code(float v){return floor(v+0.5)*64/65535;}
static const float3 W=float3(0.2627,0.6780,0.0593);
float y(V v):SV_Target{return code(dot(pq(v.u),W)*876+64);}
float2 uv(V v):SV_Target{float3 c=0;float h=0.5*px.y;[unroll]for(int j=-1;j<=1;j+=2)c+=pq(v.u+float2(-1.5*px.x,j*h))+2*pq(v.u+float2(-0.5*px.x,j*h))+pq(v.u+float2(0.5*px.x,j*h));c/=8;
 float l=dot(c,W);return float2(code((c.b-l)/1.8814*896+512),code((c.r-l)/1.4746*896+512));})";
        ComPtr<ID3DBlob> b[3], e; const char* n[3] = {"vs", "y", "uv"};
        for (int i = 0; i < 3; ++i) { const HRESULT r = D3DCompile(s, strlen(s), nullptr, nullptr, nullptr, n[i], i ? "ps_5_0" : "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b[i], &e); if (FAILED(r)) throw std::runtime_error(std::string("conversion HDR : ") + (e ? static_cast<char*>(e->GetBufferPointer()) : n[i])); }
        hr(dev->CreateVertexShader(b[0]->GetBufferPointer(), b[0]->GetBufferSize(), nullptr, &vs_), "conversion HDR"); for (int i = 0; i < 2; ++i) hr(dev->CreatePixelShader(b[i + 1]->GetBufferPointer(), b[i + 1]->GetBufferSize(), nullptr, &ps_[i]), "conversion HDR");
        D3D11_SAMPLER_DESC sd{}; sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX; hr(dev->CreateSamplerState(&sd, &sam_), "conversion HDR");
        hr(dev->CreateShaderResourceView(src, nullptr, &in_), "conversion HDR"); D3D11_BUFFER_DESC bd{16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER}; hr(dev->CreateBuffer(&bd, nullptr, &k_), "conversion HDR");
    }
    struct Views { ComPtr<ID3D11RenderTargetView> y, uv; };
    static Views views(ID3D11Device* dev, ID3D11Texture2D* t) { Views v; D3D11_RENDER_TARGET_VIEW_DESC d{}; d.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D; d.Format = DXGI_FORMAT_R16_UNORM; hr(dev->CreateRenderTargetView(t, &d, &v.y), "cible P010"); d.Format = DXGI_FORMAT_R16G16_UNORM; hr(dev->CreateRenderTargetView(t, &d, &v.uv), "cible P010"); return v; }
    void run(ID3D11DeviceContext* c, const Views& v, const RECT& r) {
        const float px[4] = {1.f / float(r.right - r.left), 1.f / float(r.bottom - r.top), 0, 0}, by[4] = {64 * 64 / 65535.f}, bc[4] = {512 * 64 / 65535.f, 512 * 64 / 65535.f};
        c->UpdateSubresource(k_.Get(), 0, nullptr, px, 0, 0); c->ClearRenderTargetView(v.y.Get(), by); c->ClearRenderTargetView(v.uv.Get(), bc);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->IASetInputLayout(nullptr); c->VSSetShader(vs_.Get(), nullptr, 0); ID3D11SamplerState* s = sam_.Get(); c->PSSetSamplers(0, 1, &s); ID3D11ShaderResourceView* i = in_.Get(); c->PSSetShaderResources(0, 1, &i); ID3D11Buffer* k = k_.Get(); c->PSSetConstantBuffers(0, 1, &k); c->OMSetBlendState(nullptr, nullptr, ~0u);
        for (int p = 0; p < 2; ++p) { const float d = p ? 2.f : 1.f; D3D11_VIEWPORT vp{float(r.left) / d, float(r.top) / d, float(r.right - r.left) / d, float(r.bottom - r.top) / d, 0, 1}; c->RSSetViewports(1, &vp); ID3D11RenderTargetView* t = p ? v.uv.Get() : v.y.Get(); c->OMSetRenderTargets(1, &t, nullptr); c->PSSetShader(ps_[p].Get(), nullptr, 0); c->Draw(3, 0); }
        ID3D11RenderTargetView* t = nullptr; c->OMSetRenderTargets(1, &t, nullptr); i = nullptr; c->PSSetShaderResources(0, 1, &i);
    }
private:
    ComPtr<ID3D11VertexShader> vs_; ComPtr<ID3D11PixelShader> ps_[2]; ComPtr<ID3D11SamplerState> sam_; ComPtr<ID3D11ShaderResourceView> in_; ComPtr<ID3D11Buffer> k_;
};
