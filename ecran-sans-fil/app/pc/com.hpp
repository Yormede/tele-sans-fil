#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <timeapi.h>
#include <wrl/client.h>
#include <cstdint>
#include <stdexcept>
#include <string>
using Microsoft::WRL::ComPtr;
inline void hr(HRESULT r, const char* what) { if (FAILED(r)) { char t[160]; std::snprintf(t, sizeof t, "%s (0x%08lX)", what, static_cast<unsigned long>(r)); throw std::runtime_error(t); } }
inline int64_t qpcToUs(int64_t v) { static const int64_t f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x.QuadPart; }(); return v / f * 1000000 + v % f * 1000000 / f; }
inline int64_t nowUs() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return qpcToUs(t.QuadPart); }
inline std::string utf8(const wchar_t* w) { char b[512]; const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof b, nullptr, nullptr); return n > 0 ? b : ""; }
inline std::wstring wide(const std::string& s) { wchar_t b[1024]; const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, b, 1024); return n > 0 ? b : L""; }
