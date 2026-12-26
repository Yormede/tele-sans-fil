@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist build mkdir build
cl /nologo /std:c++17 /O2 /W3 /EHsc /utf-8 /MT /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE /Fobuild\ /Fe:build\%~n1%SUFFIXE%.exe %* winmm.lib || exit /b 1
