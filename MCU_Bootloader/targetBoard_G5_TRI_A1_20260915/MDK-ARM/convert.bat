@echo off
rem Build bootloader raw image bootload.bin from fromelf.
rem fromelf path is probed at run time: registry(64/32-bit view) Keil root -> recursive search under Keil ARM root -> PATH.
rem No machine-specific absolute path is written here.
setlocal
set "FROMELF="
set "KEIL_ARM="
for %%K in ("HKLM\SOFTWARE\Keil\Products\MDK" "HKLM\SOFTWARE\WOW6432Node\Keil\Products\MDK") do (
  if not defined KEIL_ARM for /f "tokens=2,*" %%a in ('reg query %%K /v Path 2^>nul ^| findstr /i "REG_SZ"') do set "KEIL_ARM=%%b"
)
rem AC5 directory names differ per machine (ARMCC\bin, ARMCC\bin64, ARMCC_506\BIN, ...): search recursively
if defined KEIL_ARM for /f "delims=" %%i in ('dir /b /s "%KEIL_ARM%\fromelf.exe" 2^>nul') do if not defined FROMELF set "FROMELF=%%i"
for /f "delims=" %%i in ('where fromelf 2^>nul') do if not defined FROMELF set "FROMELF=%%i"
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
