@echo off
chcp 65001 >nul
title JARVIS — Flash من GitHub
color 0A

echo.
echo  =========================================
echo   JARVIS PRIME - Flash من ملف .bin
echo  =========================================
echo.
echo  الاستخدام: اسحب ملف .bin على هذا السكريبت
echo  أو شغّله وأدخل مسار الملف يدوياً
echo.

:: ── الملف: إما من سحب أو إدخال يدوي ────────────────────────
set "BIN=%~1"
if "%BIN%"=="" (
  set /p "BIN=أدخل مسار ملف .bin: "
)
if not exist "%BIN%" (
  echo  [ERROR] الملف مو موجود: %BIN%
  pause & exit /b 1
)
echo  [OK] الملف: %BIN%
echo.

:: ── الكشف عن esptool ──────────────────────────────────────────
set "ESPTOOL="
set "CLI=%~dp0Jarvis\arduino-cli-bin\arduino-cli.exe"

:: نستخدم esptool اللي يثبّته arduino-cli ESP32
for /d %%D in ("%LOCALAPPDATA%\Arduino15\packages\esp32\tools\esptool_py\*") do set "ESPTOOL=%%D\esptool.exe"
if not exist "%ESPTOOL%" (
  for /d %%D in ("%APPDATA%\Arduino15\packages\esp32\tools\esptool_py\*") do set "ESPTOOL=%%D\esptool.exe"
)
if not exist "%ESPTOOL%" where esptool.py >nul 2>&1 && set "ESPTOOL=esptool.py"
if not exist "%ESPTOOL%" where esptool >nul 2>&1 && set "ESPTOOL=esptool"

if "%ESPTOOL%"=="" (
  echo  [ERROR] ما لقينا esptool!
  echo.
  echo  ثبّته بـ:  pip install esptool
  echo  أو استخدم arduino-cli للفلش:
  echo  arduino-cli upload --fqbn esp32:esp32:esp32 --port COMx --input-file "ملف.bin"
  pause & exit /b 1
)
echo  [OK] esptool: %ESPTOOL%
echo.

:: ── الكشف عن COM port ────────────────────────────────────────
set "PORT=COM5"
for /f "tokens=*" %%L in ('powershell -NoProfile -Command ^
  "Get-WMIObject Win32_PnPEntity | Where-Object { $_.Name -match 'CH9102|CP210|CH340|USB-SERIAL|USB Serial' } | ForEach-Object { ($_.Name -match '\((COM\d+)\)' | Out-Null); $Matches[1] } | Select-Object -First 1" 2^>nul') do set "PORT=%%L"

echo  [OK] البورت: %PORT%
echo.

:: ── الفلش ───────────────────────────────────────────────────
echo  [1/1] فلش على %PORT%...
"%ESPTOOL%" --chip esp32 --port %PORT% --baud 921600 write_flash 0x10000 "%BIN%"

if errorlevel 1 (
  echo.
  echo  [ERROR] الفلش فشل! جرب:
  echo  - اضغط BOOT على الجهاز وأعد المحاولة
  echo  - أو استخدم arduino-cli:
  echo    arduino-cli upload --fqbn esp32:esp32:esp32 --port %PORT% --input-file "%BIN%"
  pause & exit /b 1
)

echo.
echo  =========================================
echo   JARVIS جاهز!
echo   وصّل موبايلك على WiFi: Jarvis-Setup
echo   ثم افتح: 192.168.4.1
echo  =========================================
pause
