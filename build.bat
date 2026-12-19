@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"

if not defined CXX if exist "C:\msys64\ucrt64\bin\g++.exe" set "CXX=C:\msys64\ucrt64\bin\g++.exe"
if not defined CXX set "CXX=g++"
if exist "C:\msys64\ucrt64\bin\g++.exe" set "PATH=C:\msys64\ucrt64\bin;%PATH%"

set "ENGINE_SOURCES="
for %%F in (engine\*.cpp) do set "ENGINE_SOURCES=!ENGINE_SOURCES! %%F"

if not exist quantised.bin (
    echo ERROR: quantised.bin not found next to build.bat
    pause
    exit /b 1
)

echo Embedding quantised.bin...
objcopy -I binary -O pe-x86-64 -B i386:x86-64 quantised.bin quantised.o
if errorlevel 1 (
    pause
    exit /b 1
)

echo Building transfo0429o.exe...
%CXX% -O3 -DNDEBUG -march=native -mtune=native -flto -static -std=c++20 -Wall -Wextra -DUSE_POPCNT -DUSE_SSE41 -DUSE_SSSE3 -DUSE_SSE2 -DUSE_AVX2 -DUSE_BMI2 -mavx2 -mbmi -mbmi2 -msse4.1 -mpopcnt -I. -Iengine -o transfo0429o.exe main.cpp !ENGINE_SOURCES! quantised.o
if errorlevel 1 (
    pause
    exit /b 1
)

echo Build successful: transfo0429o.exe
pause
exit /b 0