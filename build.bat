@echo off
setlocal
set GPP=C:\Strawberry\c\bin\g++.exe
if not exist "%GPP%" (
    where g++ >nul 2>&1
    if errorlevel 1 (
        echo ERROR: g++ not found. Install MinGW-W64 or update GPP path in build.bat.
        pause
        exit /b 1
    )
    set GPP=g++
)

echo Building MinecraftMacro.exe...
"%GPP%" -std=c++20 -O2 -Wall -Wextra -municode -mwindows -static ^
    -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX ^
    src\main.cpp ^
    -o MinecraftMacro.exe ^
    -luser32 -lgdi32 -lshell32

if errorlevel 1 (
    echo Build FAILED.
    exit /b 1
)

echo Build SUCCEEDED: MinecraftMacro.exe
endlocal
