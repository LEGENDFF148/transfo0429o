@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"

if not defined CXX if exist "C:\msys64\ucrt64\bin\g++.exe" set "CXX=C:\msys64\ucrt64\bin\g++.exe"
if not defined CXX set "CXX=g++"
if exist "C:\msys64\ucrt64\bin\g++.exe" set "PATH=C:\msys64\ucrt64\bin;%PATH%"

set "ENGINE_SOURCES="
for %%F in (engine\*.cpp) do set "ENGINE_SOURCES=!ENGINE_SOURCES! %%F"

rem This set needs an AVX2 + BMI2 CPU (any Intel Haswell+ / AMD Zen+).
set "SF_ARCH=-DUSE_POPCNT -DUSE_SSE41 -DUSE_SSSE3 -DUSE_SSE2 -DUSE_AVX2 -DUSE_BMI2 -mavx2 -mbmi -mbmi2 -msse4.1 -mpopcnt"

echo Building benchmark_test.exe...
%CXX% -O3 -DNDEBUG -march=native -mtune=native -flto -static -pthread -std=c++20 -Wall -Wextra %SF_ARCH% -DNNUE_EMBEDDING_OFF -I. -Iengine -o benchmark_test.exe benchmark_main.cpp benchmark.cpp !ENGINE_SOURCES! -Wl,--stack,16777216 -Wl,--whole-archive -lwinpthread -Wl,--no-whole-archive
if errorlevel 1 exit /b 1

echo Build successful: benchmark_test.exe
echo.
echo Run examples:
echo   set BENCH_THREADS=4 ^& set BENCH_NNUE=1 ^& set BENCH_DEPTH=16 ^& benchmark_test.exe
echo   set BENCH_THREADS=1 ^& set BENCH_NNUE=0 ^& set BENCH_DEPTH=14 ^& benchmark_test.exe
pause
exit /b 0
