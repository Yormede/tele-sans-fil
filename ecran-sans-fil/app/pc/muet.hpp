// Couper le son du PC pendant la diffusion, sans changement durable : un gardien (ce même programme, relancé
// avec --garde) le rétablit même si l'appli plante. Un son déjà coupé par l'utilisateur reste coupé.
#pragma once
#include "com.hpp"
#include <endpointvolume.h>
#include <mmdeviceapi.h>
class LocalMute {
public:
    ~LocalMute() { off(); }
    static bool set(const std::wstring& id, bool m, bool* was = nullptr) {
        ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; ComPtr<IAudioEndpointVolume> v; BOOL b = FALSE;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) || FAILED(en->GetDevice(id.c_str(), &d)) || FAILED(d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &v)) || FAILED(v->GetMute(&b))) return false;
        if (was) *was = b != FALSE;
        return SUCCEEDED(v->SetMute(m, nullptr));
    }
    bool on() {
        off(); ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; wchar_t* id = nullptr;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) || FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) || FAILED(d->GetId(&id))) return false;
        id_ = id; CoTaskMemFree(id);
        ComPtr<IAudioEndpointVolume> v; BOOL b = FALSE; if (FAILED(d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &v)) || FAILED(v->GetMute(&b)) || b) { id_.clear(); return false; }   // déjà muet : rien à faire
        if (!guard()) { id_.clear(); return false; }                      // pas de gardien, pas de coupure
        return set(id_, true);
    }
    void off() { if (id_.empty()) return; set(id_, false); id_.clear(); if (done_) { SetEvent(done_); CloseHandle(done_); done_ = nullptr; } }
    static int guardMain(DWORD pid, HANDLE ev, const std::wstring& id) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED); HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid); HANDLE h[2] = {ev, p};
        const DWORD r = p ? WaitForMultipleObjects(2, h, FALSE, INFINITE) : WAIT_OBJECT_0 + 1; if (r != WAIT_OBJECT_0) set(id, false);
        return 0;
    }
private:
    bool guard() {
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; done_ = CreateEventW(&sa, TRUE, FALSE, nullptr); wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring c = L"\"" + std::wstring(exe) + L"\" --garde " + std::to_wstring(GetCurrentProcessId()) + L" " + std::to_wstring(uintptr_t(done_)) + L" \"" + id_ + L"\"";
        STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{}; const BOOL ok = CreateProcessW(exe, c.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        if (ok) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); } return ok != FALSE;
    }
    std::wstring id_; HANDLE done_ = nullptr;
};
