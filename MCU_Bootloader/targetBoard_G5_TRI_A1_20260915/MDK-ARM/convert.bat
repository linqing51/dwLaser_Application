@echo off
rem 由 fromelf 生成 bootloader 裸镜像 bootload.bin。
rem fromelf 路径实时探测：注册表 Keil MDK 安装根 -> PATH -> 常见安装目录，不写死本机绝对路径。
setlocal
set "FROMELF="
for /f "tokens=2,*" %%a in ('reg query "HKLM\SOFTWARE\WOW6432Node\Keil\Products\MDK" /v Path 2^>nul ^| findstr /i "REG_SZ"') do set "KEIL_ARM=%%b"
if defined KEIL_ARM if exist "%KEIL_ARM%\ARMCC\bin\fromelf.exe" set "FROMELF=%KEIL_ARM%\ARMCC\bin\fromelf.exe"
if not defined FROMELF if exist "%KEIL_ARM%\ARMCC_506\BIN\fromelf.exe" set "FROMELF=%KEIL_ARM%\ARMCC_506\BIN\fromelf.exe"
for /f "delims=" %%i in ('where fromelf 2^>nul') do if not defined FROMELF set "FROMELF=%%i"
if not defined FROMELF if exist "C:\Keil_v5\ARM\ARMCC_506\BIN\fromelf.exe" set "FROMELF=C:\Keil_v5\ARM\ARMCC_506\BIN\fromelf.exe"
if not defined FROMELF (
  echo convert.bat: ERROR fromelf not found. Install MDK ARMCC or add fromelf to PATH.
  exit /b 1
)
echo convert.bat: using "%FROMELF%"
del bootload.bin 2>nul
rem --bincombined is required: the image has two load regions (LR_IROM1 + LR_VER).
rem Using --bin instead would create a bootload.bin directory with one file per region.
"%FROMELF%" --bincombined --output .\bootload.bin .\targetBoard_G5_TRI_A1_20260915\targetBoard_G5_TRI_A1_20260915.axf
endlocal
