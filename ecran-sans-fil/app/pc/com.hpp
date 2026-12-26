#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm")
#include <timeapi.h>
#include <wrl/client.h>
#include <cstdint>
#include <stdexcept>
#include <string>
using Microsoft::WRL::ComPtr;
inline void hr(HRESULT r, const char* what) { if (FAILED(r)) { char t[160]; std::snprintf(t, sizeof t, "%s (0x%08lX)", what, static_cast<unsigned long>(r)); throw std::runtime_error(t); } }
inline int64_t qpcToUs(int64_t v) { static const int64_t f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x.QuadPart; }(); return v / f * 1000000 + v % f * 1000000 / f; }
// Windows 11 repasse l'horloge à 15,6 ms quand la fenêtre est réduite ou cachée : le son partait alors par paquets de 16 ms
// et la télé devait grossir sa réserve. Cette exemption garde 1 ms tant que le programme tourne.
inline void sharpTimer(bool on = true) {
    static const bool once = timeBeginPeriod(1) == 0; (void)once;
    PROCESS_POWER_THROTTLING_STATE p{PROCESS_POWER_THROTTLING_CURRENT_VERSION, on ? PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION | PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0ul, 0};
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &p, sizeof p);
}
inline int64_t nowUs() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return qpcToUs(t.QuadPart); }
inline std::string utf8(const wchar_t* w) { char b[512]; const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof b, nullptr, nullptr); return n > 0 ? b : ""; }
inline std::wstring wide(const std::string& s) { wchar_t b[1024]; const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, b, 1024); return n > 0 ? b : L""; }
