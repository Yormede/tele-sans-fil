// Écran virtuel par le pilote Parsec VDD déjà installé, sans droits administrateur.
// Interface publique du pilote d'après parsec-vdd de Nguyen Duy (voir THIRD-PARTY.md).
// Le pilote retire l'écran de lui-même si le programme ne donne plus signe de vie : un plantage ne laisse rien.
#pragma once
#include "com.hpp"
#include <setupapi.h>
#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>
#pragma comment(lib, "setupapi")
#pragma comment(lib, "user32")

class VirtualDisplay {
public:
    ~VirtualDisplay() { close(); }
    static bool installed() { HANDLE h = openDriver(); if (h == INVALID_HANDLE_VALUE) return false; CloseHandle(h); return true; }
    const std::wstring& device() const { return name_; }

    void open(int w, int h, int hz) {
        close();
        const std::vector<std::wstring> before = active();
        h_ = openDriver();
        if (h_ == INVALID_HANDLE_VALUE) throw std::runtime_error("Le pilote d'écran virtuel Parsec est introuvable");
        index_ = int(control(0x0022e004));                     // ajouter
        if (index_ < 0) { CloseHandle(h_); h_ = INVALID_HANDLE_VALUE; throw std::runtime_error("Le pilote refuse de créer un écran"); }
        control(0x0022a00c);
        run_ = true;
        alive_ = std::thread([this] { while (run_) { if (!quiet_) control(0x0022a00c); Sleep(40); } });
        try {
            for (int i = 0; i < 100 && name_.empty(); ++i) {   // Windows met un moment à l'annoncer
                Sleep(100);
                for (const auto& d : devices()) if (std::find(before.begin(), before.end(), d) == before.end()) name_ = d;
            }
            if (name_.empty()) throw std::runtime_error("L'écran virtuel n'apparaît pas dans Windows");
            w_ = w; hz_ = hz0_ = hz; hh_ = h; place(w, h, hz);
            // À la première utilisation, Windows peut encore détacher l'écran juste après : on attend qu'il soit stable.
            for (int i = 0, ok = 0; i < 80 && ok < 15; ++i) { Sleep(100); if (attached()) ++ok; else { ok = 0; place(w, h, hz); } }
        } catch (...) { close(); throw; }
    }
    bool attached() const { DISPLAY_DEVICEW d{sizeof d}; for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); ++i) if (name_ == d.DeviceName) return (d.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0; return false; }
    // Détaché entre-temps (Win+P) : on le remet. Retiré par le pilote (veille du PC) : on en crée un autre.
    void ensure() {
        if (!hz0_) return;
        if (h_ != INVALID_HANDLE_VALUE) { const auto d = devices(); if (std::find(d.begin(), d.end(), name_) != d.end()) { if (!attached()) place(w_, hh_, hz_); return; } }
        open(w_, hh_, hz0_);
    }
    void resize(int w, int h) { if (h_ != INVALID_HANDLE_VALUE) place(w_ = w, hh_ = h, hz_); }
    void testSleep(bool q) { quiet_ = q; }   // essais : ne plus donner signe de vie au pilote
    void close() {
        if (h_ == INVALID_HANDLE_VALUE) return;
        run_ = false; if (alive_.joinable()) alive_.join();
        const uint32_t i = uint32_t(index_);
        uint8_t data[2] = {uint8_t(i >> 8), uint8_t(i)};       // indice en gros-boutiste
        control(0x0022a008, data, 2); control(0x0022a00c);
        CloseHandle(h_); h_ = INVALID_HANDLE_VALUE; name_.clear();
    }

private:
    static HANDLE openDriver() {
        static const GUID g = {0x00b41627, 0x04c4, 0x429e, {0xa2, 0x6e, 0x02, 0x65, 0xcf, 0x50, 0xc8, 0xfa}};
        HANDLE out = INVALID_HANDLE_VALUE;
        HDEVINFO s = SetupDiGetClassDevsW(&g, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (s == INVALID_HANDLE_VALUE) return out;
        SP_DEVICE_INTERFACE_DATA d{sizeof d};
        for (DWORD i = 0; out == INVALID_HANDLE_VALUE && SetupDiEnumDeviceInterfaces(s, nullptr, &g, i, &d); ++i) {
            DWORD n = 0; SetupDiGetDeviceInterfaceDetailW(s, &d, nullptr, 0, &n, nullptr);
            std::vector<uint8_t> b(n + 8); auto* p = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(b.data()); p->cbSize = sizeof *p;
            if (SetupDiGetDeviceInterfaceDetailW(s, &d, p, n, nullptr, nullptr))
                out = CreateFileW(p->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, nullptr);
        }
        SetupDiDestroyDeviceInfoList(s);
        return out;
    }
    int32_t control(DWORD code, const void* in = nullptr, size_t n = 0) {
        uint8_t b[32]{}; if (in) memcpy(b, in, n);
        OVERLAPPED o{}; o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD r = 0, got = 0; DeviceIoControl(h_, code, b, sizeof b, &r, sizeof r, nullptr, &o);
        const BOOL ok = GetOverlappedResultEx(h_, &o, &got, 5000, FALSE);
        if (!ok && GetLastError() == WAIT_TIMEOUT) { CancelIoEx(h_, &o); GetOverlappedResult(h_, &o, &got, TRUE); }
        CloseHandle(o.hEvent); return ok ? int32_t(r) : -1;
    }
    static std::vector<std::wstring> devices() {   // sorties du pilote Parsec
        std::vector<std::wstring> v; DISPLAY_DEVICEW d{sizeof d};
        for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); ++i) {
            DISPLAY_DEVICEW m{sizeof m};
            if (wcsstr(d.DeviceString, L"Parsec Virtual Display") && EnumDisplayDevicesW(d.DeviceName, 0, &m, 0)) v.push_back(d.DeviceName);
        }
        return v;
    }
    static std::vector<std::wstring> active() { return devices(); }
    void place(int w, int h, int hz) {
        DEVMODEW p{}; p.dmSize = sizeof p; DISPLAY_DEVICEW d{sizeof d}; int right = 0;
        for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); ++i)
            if ((d.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && name_ != d.DeviceName && EnumDisplaySettingsExW(d.DeviceName, ENUM_CURRENT_SETTINGS, &p, 0)) right = std::max(right, int(p.dmPosition.x + int(p.dmPelsWidth)));
        DEVMODEW m{}; m.dmSize = sizeof m; m.dmPosition.x = right; m.dmPosition.y = 0; m.dmPelsWidth = DWORD(w); m.dmPelsHeight = DWORD(h); m.dmDisplayFrequency = DWORD(hz); m.dmBitsPerPel = 32;
        m.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_BITSPERPEL;
        LONG r = ChangeDisplaySettingsExW(name_.c_str(), &m, nullptr, CDS_UPDATEREGISTRY | CDS_NORESET, nullptr);   // jamais CDS_SET_PRIMARY
        if (r == DISP_CHANGE_SUCCESSFUL) r = ChangeDisplaySettingsExW(nullptr, nullptr, nullptr, 0, nullptr);
        if (r != DISP_CHANGE_SUCCESSFUL) throw std::runtime_error("Mode " + std::to_string(w) + "x" + std::to_string(h) + " refusé par l'écran virtuel (" + std::to_string(r) + ")");
        for (int i = 0; i < 50; ++i) { Sleep(100); if (EnumDisplaySettingsExW(name_.c_str(), ENUM_CURRENT_SETTINGS, &p, 0) && int(p.dmPelsWidth) == w && int(p.dmPelsHeight) == h) return; }
        throw std::runtime_error("L'écran virtuel n'a pas pris le mode demandé");
    }
    std::atomic<bool> quiet_{false}; HANDLE h_ = INVALID_HANDLE_VALUE; int index_ = -1, w_ = 0, hh_ = 0, hz_ = 60, hz0_ = 0; std::atomic<bool> run_{false}; std::thread alive_; std::wstring name_;
};
