
@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"

set "CXX=C:\msys64\ucrt64\bin\g++.exe"
set "OBJCOPY=C:\msys64\ucrt64\bin\objcopy.exe"
set "NM=C:\msys64\ucrt64\bin\nm.exe"

REM Configure MSYS2 runtime DLL search path
set "PATH=C:\msys64\ucrt64\bin;C:\msys64\usr\bin;%PATH%"

set "RESOURCE=quantised_resource.o"
set "OUTPUT=transfo0429o.exe"
set "LOG=build_log.txt"

echo ==========================================
echo       IVY BRIDGE CHESS ENGINE BUILD
echo ==========================================

if not exist "%CXX%" (
    echo ERROR: GCC not found.
    pause
    exit /b 1
)

if not exist "engine\quantised.bin" (
    echo ERROR: engine\quantised.bin not found.
    pause
    exit /b 1
)

echo.
echo [1/4] Embedding quantised.bin...

pushd engine

"%OBJCOPY%" -I binary -O pe-x86-64 -B i386:x86-64 ^
--rename-section .data=.rdata,alloc,load,readonly,data,contents ^
quantised.bin ..\%RESOURCE%

set "EMBED_RC=!ERRORLEVEL!"
popd

if not "!EMBED_RC!"=="0" (
    echo ERROR: Embedding failed.
    pause
    exit /b 1
)

echo.
echo [2/4] Checking embedded symbols...

"%NM%" "%RESOURCE%" | findstr "quantised_bin"

echo.
echo [3/4] Collecting engine sources...

set "ENGINE_SOURCES="

for %%F in (engine\*.cpp) do (
    set "ENGINE_SOURCES=!ENGINE_SOURCES! %%F"
)

echo.
echo [4/4] Compiling Ivy Bridge engine...

"%CXX%" -O3 -DNDEBUG ^
-march=ivybridge -mtune=ivybridge ^
-mno-avx2 -mno-bmi -mno-bmi2 ^
-flto -static -std=c++20 ^
-Wall -Wextra -fmax-errors=5 ^
-DUSE_POPCNT -DUSE_SSE41 -DUSE_SSSE3 -DUSE_SSE2 ^
-I. -Iengine ^
-o "%OUTPUT%" ^
main.cpp !ENGINE_SOURCES! "%RESOURCE%" > "%LOG%" 2>&1

set "BUILD_RC=!ERRORLEVEL!"

if not "!BUILD_RC!"=="0" (
    echo.
    echo BUILD FAILED. Exit code: !BUILD_RC!
    type "%LOG%"
    pause
    exit /b 1
)

if not exist "%OUTPUT%" (
    echo ERROR: Executable was not generated.
    pause
    exit /b 1
)

del "%RESOURCE%"

echo.
echo ==========================================
echo          BUILD SUCCESSFUL
echo ==========================================
echo Executable: %OUTPUT%
echo CPU: Intel Ivy Bridge
echo Embedded data: quantised.bin
echo Static linking: Enabled
echo LTO: Enabled
echo ==========================================

pause
exit /b 0
