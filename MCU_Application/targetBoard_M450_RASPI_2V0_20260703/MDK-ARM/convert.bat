@echo off
rem Build app raw image ld_mcu.bin from fromelf (used by bootloader upgrade compare).
rem fromelf path is probed at run time: registry(64/32-bit view) Keil root -> recursive search under Keil ARM root -> PATH.
rem No machine-specific absolute path is written here.
setlocal
rem 某些构建壳(CI / 受限 PATH)里 System32 不在 PATH 上, reg/where 会直接找不到,
rem 导致下面探测一律失败, 先兜底补回系统目录。
if defined SystemRoot set "PATH=%SystemRoot%\System32;%SystemRoot%;%PATH%"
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
del ld_mcu.bin 2>nul
"%FROMELF%" --bin --output .\ld_mcu.bin .\targetBoard_M450_RASPI_2V0_20260703\targetBoard_M450_RASPI_2V0_20260703.axf
endlocal