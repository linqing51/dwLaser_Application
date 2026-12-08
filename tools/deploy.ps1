# ----------------------------------------------------------------------------
# deploy.ps1 - 构建 + SWD 烧录 + 复位一条龙, 一次往返完成, 替代分步构建/烧录
# 用法:
#   tools\deploy.ps1                 # 完整 Rebuild 后 SWD 烧录并复位 (默认 Mode=Full, 烧录一律 Full)
#   tools\deploy.ps1 -Mode Inc       # 增量构建后烧录 (仅排障, 非交付; 烧录应当用 Full)
#   tools\deploy.ps1 -SkipBuild      # 不构建, 直接烧录现有 hex
#   tools\deploy.ps1 -NoReset        # 烧录后不自动复位
# 退出码: 0=构建0 Error 且 Download verified; 1=构建失败/烧录失败。
# ----------------------------------------------------------------------------
param(
  [ValidateSet('Inc','Full')][string]$Mode = 'Full',
  [switch]$SkipBuild,
  [string]$Hex,
  [string]$Programmer,
  [switch]$NoReset
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$buildScript = Join-Path $repoRoot 'tools\build.ps1'

# 1) 构建(除非跳过)
if (-not $SkipBuild) {
  & $buildScript -Mode $Mode
  if ($LASTEXITCODE -ne 0) { Write-Host 'deploy: 构建失败, 已中止烧录' -ForegroundColor Red; exit 1 }
}

# 2) 定位 hex
if (-not $Hex) {
  $Hex = Join-Path $repoRoot 'MCU_Application\targetBoard_G5_TRI_A1_20260915\MDK-ARM\targetBoard_G5_TRI_A1_20260915\MCU_Application.hex'
}
if (-not (Test-Path -LiteralPath $Hex)) { Write-Host "deploy: hex 不存在 -> $Hex" -ForegroundColor Red; exit 1 }

# 3) 探测 STM32_Programmer_CLI
if (-not $Programmer) {
  $cmd = Get-Command STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue
  if ($cmd) { $Programmer = $cmd.Source }
  else { $Programmer = 'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe' }
}
if (-not (Test-Path -LiteralPath $Programmer)) { Write-Host "deploy: 烧录工具不存在 -> $Programmer" -ForegroundColor Red; exit 1 }

# 4) 烧录(可选复位)
$argList = @('-c','port=SWD','mode=UR','-d',$Hex)
if (-not $NoReset) { $argList += '-Rst' }
$out = & $Programmer @argList 2>&1
$tail = ($out | Select-Object -Last 6)
$tail | ForEach-Object { Write-Host $_ }

if (($out -match 'Download verified|File download complete') -and -not ($out -match 'Error|error:')) {
  Write-Host 'deploy: 烧录成功' -ForegroundColor Green
  exit 0
}
Write-Host 'deploy: 烧录失败, 请查看上方输出' -ForegroundColor Red
exit 1
