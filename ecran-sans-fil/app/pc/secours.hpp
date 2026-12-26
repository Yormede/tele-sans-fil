// Si l'appli plante pendant la diffusion, un second exemplaire (--secours) la relance et la diffusion reprend.
// Rien n'est relancé après un arrêt voulu, une fermeture ou un arrêt par le gestionnaire des tâches.
#pragma once
#include <string>
#include <windows.h>
class Rescue {
public:
    ~Rescue() { off(); }
    void on() {
        off(); SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; done_ = CreateEventW(&sa, TRUE, FALSE, nullptr);
        start(L"--secours " + std::to_wstring(GetCurrentProcessId()) + L" " + std::to_wstring(uintptr_t(done_)), TRUE);
    }
    void off() { if (done_) { SetEvent(done_); CloseHandle(done_); done_ = nullptr; } }
    static int guardMain(DWORD pid, HANDLE ev) {
        const HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return 0;
        const ULONGLONG t = GetTickCount64(); HANDLE h[2] = {ev, p}; if (WaitForMultipleObjects(2, h, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return 0;
        DWORD code = 0; GetExitCodeProcess(p, &code); if (code < 0xC0000000 || GetTickCount64() - t < 30000) return 0;   // vrai plantage seulement, et pas en boucle
        Sleep(1000); start(L"--reprendre", FALSE); return 0;
    }
private:
    static void start(const std::wstring& args, BOOL inherit) {
        wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH); std::wstring c = L"\"" + std::wstring(exe) + L"\" " + args;
        STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{}; if (CreateProcessW(exe, c.data(), nullptr, nullptr, inherit, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    }
    HANDLE done_ = nullptr;
};
