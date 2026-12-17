@echo off
setlocal
cd /d "%~dp0"
rem Use LLVM-MinGW (UCRT) with its bin directory on PATH.
if not exist ..\build mkdir ..\build
call :make x86_64 x64 || exit /b 1
call :make aarch64 ARM64 || exit /b 1
call :make i686 x86 || exit /b 1
exit /b 0
:make
%1-w64-mingw32-windres -i app.rc -o ..\build\%2.o || exit /b 1
%1-w64-mingw32-clang++ -std=c++17 -D_WIN32_WINNT=0x0A00 -DUNICODE -D_UNICODE -Wall -Wno-unqualified-std-cast-call -O2 -static -municode -mwindows -s app.cpp ..\build\%2.o -lsetupapi -lpdh -lwtsapi32 -ldwmapi -lgdi32 -lshell32 -ladvapi32 -luuid -o ..\build\DiskPause-%2.exe || exit /b 1
exit /b 0