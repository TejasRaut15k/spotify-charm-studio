@echo off
setlocal enabledelayedexpansion
title SpotifyCharm Studio - 1-Click Setup
cd /d "%~dp0"

echo ==================================================
echo   SpotifyCharm Studio - One-Click Setup ^& Launch
echo ==================================================
echo.

where node >nul 2>&1
if errorlevel 1 (
  echo [ERROR] Node.js is required. Install from https://nodejs.org/ and run again.
  pause
  exit /b 1
)

echo [1/4] Installing Companion App packages...
pushd companion-app
call npm install
if errorlevel 1 (
  echo [ERROR] npm install failed.
  popd
  pause
  exit /b 1
)

echo [2/4] Building Offline Companion App...
call npm run build
if errorlevel 1 (
  echo [ERROR] App build failed.
  popd
  pause
  exit /b 1
)
popd

echo [3/4] Checking PlatformIO for ESP32 firmware...
set "PIO_EXE=%USERPROFILE%\.platformio\penv\Scripts\platformio.exe"
if exist "!PIO_EXE!" (
  echo Flashing ESP32 firmware via PlatformIO...
  "!PIO_EXE!" run -t upload -d firmware
) else (
  where pio >nul 2>&1
  if not errorlevel 1 (
    pio run -t upload -d firmware
  ) else (
    echo [INFO] PlatformIO CLI not found - open firmware\ in VS Code PlatformIO to upload.
  )
)

where adb >nul 2>&1
if not errorlevel 1 (
  adb reverse tcp:5173 tcp:5173 >nul 2>&1
)

echo [4/4] Starting SpotifyCharm Companion App on http://localhost:5173 ...
echo       On Android Chrome: open http://localhost:5173 and tap "Install".
start "" "http://localhost:5173"
pushd companion-app
call npm run preview -- --port 5173
popd
