@echo off
setlocal
cd /d "%~dp0"
if not exist "HmiTwin.exe" (
  echo Building HmiTwin.exe ...
  "C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /optimize+ /target:exe /out:HmiTwin.exe /r:System.dll /r:System.Xml.dll /r:System.Web.Extensions.dll Program.cs
  if errorlevel 1 goto :error
)
start "HmiTwin bridge" /min HmiTwin.exe
timeout /t 2 /nobreak >nul
start "" "http://localhost:8777/"
exit /b 0
:error
echo Build failed.
pause
exit /b 1
