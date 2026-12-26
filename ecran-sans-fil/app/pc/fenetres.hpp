// Déplace des fenêtres entre l'écran du PC et l'écran de la télé, en gardant leur état (plein écran, agrandie, normale).
#pragma once
#include "com.hpp"
#include <dwmapi.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#pragma comment(lib, "dwmapi")
namespace fenetres {
inline HMONITOR monitorOf(const std::wstring& device) {
    struct Q { const std::wstring* d; HMONITOR m; } q{&device, nullptr};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL { auto* q = reinterpret_cast<Q*>(l); MONITORINFOEXW i; i.cbSize = sizeof i; if (GetMonitorInfoW(m, &i) && *q->d == i.szDevice) { q->m = m; return FALSE; } return TRUE; }, LPARAM(&q));
    return q.m;
}
inline HMONITOR primary() { return MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY); }
// Une vraie fenêtre d'un autre programme : ni bureau, ni barre des tâches, ni fenêtre cachée.
inline bool movable(HWND h) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid); if (!h || pid == GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER) || !GetWindowTextLengthW(h) || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return false;
    DWORD cloaked = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked); if (cloaked) return false;
    wchar_t c[64]{}; GetClassNameW(h, c, 64); for (auto* x : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) if (!wcscmp(c, x)) return false;
    return true;
}
// Taille et place d'avant l'envoi, pour les fenêtres que nous avons agrandies nous-mêmes.
inline std::map<HWND, RECT>& homes() { static std::map<HWND, RECT> m; return m; }
inline bool move(HWND h, HMONITOR to, bool enlarge, bool raise = true) {
    const HMONITOR from = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST); MONITORINFO a{sizeof a}, b{sizeof b}; if (!to || from == to || IsHungAppWindow(h) || !GetMonitorInfoW(from, &a) || !GetMonitorInfoW(to, &b)) return false;
    const UINT keep = SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER; RECT r{}; GetWindowRect(h, &r); const bool mini = IsIconic(h), zoomed = IsZoomed(h);
    if (!mini && !zoomed && EqualRect(&r, &a.rcMonitor)) { const RECT& m = b.rcMonitor; if (!SetWindowPos(h, nullptr, m.left, m.top, m.right - m.left, m.bottom - m.top, keep)) return false; }   // plein écran
    else {
        if (mini || zoomed) ShowWindow(h, SW_SHOWNOACTIVATE);
        GetWindowRect(h, &r); if (enlarge && !zoomed) homes()[h] = r; else if (enlarge) homes().erase(h); const RECT& s = a.rcWork; const RECT& d = b.rcWork; const double kx = double(d.right - d.left) / (s.right - s.left), ky = double(d.bottom - d.top) / (s.bottom - s.top);
        const int w = std::min<int>(int((r.right - r.left) * kx), d.right - d.left), t = std::min<int>(int((r.bottom - r.top) * ky), d.bottom - d.top), x = std::clamp<int>(d.left + int((r.left - s.left) * kx), d.left, d.right - w), y = std::clamp<int>(d.top + int((r.top - s.top) * ky), d.top, d.bottom - t);
        if (!SetWindowPos(h, nullptr, x, y, w, t, keep)) return false;   // fenêtre d'un programme lancé en administrateur : Windows refuse
        SetWindowPos(h, nullptr, x, y, w, t, keep);                       // l'échelle a pu changer sa taille en passant d'un écran à l'autre
        if (zoomed || enlarge) ShowWindow(h, SW_SHOWMAXIMIZED); else if (mini) ShowWindow(h, SW_SHOWMINNOACTIVE);
    }
    if (raise) SetForegroundWindow(h);
    return MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) == to;
}
inline int bringBack(const std::wstring& device) {
    const HMONITOR tv = monitorOf(device); if (!tv || tv == primary()) return 0; struct Q { HMONITOR tv; std::vector<HWND> v; } q{tv, {}};
    EnumWindows([](HWND h, LPARAM l) -> BOOL { auto* q = reinterpret_cast<Q*>(l); if (movable(h) && MonitorFromWindow(h, MONITOR_DEFAULTTONULL) == q->tv) q->v.push_back(h); return TRUE; }, LPARAM(&q));
    int n = 0; for (HWND h : q.v) {
        const auto was = homes().find(h); const bool put = was != homes().end() && IsZoomed(h);   // encore telle que nous l'avons agrandie
        if (move(h, primary(), false, false)) { ++n; if (put) { const RECT r = was->second; ShowWindow(h, SW_SHOWNOACTIVATE); for (int i = 0; i < 2; ++i) SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER); } }
    }
    homes().clear(); return n;
}
}  // namespace fenetres
