@echo off
REM MAC Spoofer Windows Build Script
REM Requires: Visual Studio Build Tools or MinGW-w64

echo ============================================
echo MAC Address Spoofer - Windows Build
echo ============================================
echo.

REM Check for CMake
where cmake >nul 2>&1
if %errorlevel% neq 0 (
    echo [!] CMake not found. Trying direct compilation...
    goto :direct_compile
)

REM CMake build
echo [*] Building with CMake...
cmake -B build -G "Visual Studio 17 2022" -A x64
if %errorlevel% neq 0 (
    echo [!] CMake configuration failed, trying MinGW...
    cmake -B build -G "MinGW Makefiles"
)

cmake --build build --config Release
if %errorlevel% eq 0 (
    echo.
    echo [OK] Build successful!
    echo [*] Binary location: build\Release\spoof.exe (or build\spoof.exe for MinGW)
    goto :done
)

:direct_compile
REM Direct compilation with MSVC
echo [*] Attempting direct compilation with cl.exe...

where cl >nul 2>&1
if %errorlevel% eq 0 (
    echo [*] Found MSVC compiler
    cl /EHsc /O2 /Fe:spoof.exe spoof.cpp ^
        iphlpapi.lib wlanapi.lib ws2_32.lib setupapi.lib wininet.lib ^
        /link /MANIFESTUAC:"level='requireAdministrator' uiAccess='false'"
    if %errorlevel% eq 0 (
        echo.
        echo [OK] Build successful!
        echo [*] Binary: spoof.exe
        goto :done
    )
)

REM Try MinGW g++
echo [*] Attempting compilation with g++...
where g++ >nul 2>&1
if %errorlevel% eq 0 (
    g++ -std=c++17 -O2 -o spoof.exe spoof.cpp ^
        -liphlpapi -lwlanapi -lws2_32 -lsetupapi -lwininet
    if %errorlevel% eq 0 (
        echo.
        echo [OK] Build successful!
        echo [*] Binary: spoof.exe
        goto :done
    )
)

echo.
echo [!] Build failed. Please ensure you have one of:
echo     - Visual Studio Build Tools (with C++ workload)
echo     - MinGW-w64 with g++
echo     - CMake + a C++ compiler
echo.
exit /b 1

:done
echo.
echo ============================================
echo Build complete! Run as Administrator:
echo   spoof.exe -h          # Show help
echo   spoof.exe -l          # List interfaces  
echo   spoof.exe             # Interactive mode
echo ============================================
