# ----------------------------------------------------------------------------
# deploy.ps1 - 按目标板选择调试器：构建 + 烧录 + 复位一条龙
# 用法:
#   tools\deploy.ps1                              # 默认 G5 APP: Full Rebuild + ST-LINK 烧录 + 复位
#   tools\deploy.ps1 -Board m450_2v0              # M450 2V0 APP: Full Rebuild + OpenOCD(CMSIS-DAP) 烧录 + 复位
#   tools\deploy.ps1 -Board m450_2v0 -Target boot # M450 2V0 boot: Full Rebuild + OpenOCD(CMSIS-DAP) 烧录 + 复位
#   tools\deploy.ps1 -Mode Inc                    # 增量构建后烧录 (仅排障, 非交付; 正式烧录用 Full)
#   tools\deploy.ps1 -SkipBuild                   # 不构建, 直接烧录现有 hex
#   tools\deploy.ps1 -NoReset                     # 烧录后不自动复位
#   tools\deploy.ps1 -Board m450_2v0 -OpenOcd D:\tools\openocd\bin\openocd.exe
# 说明:
#   - Board: g5       -> ST-LINK + STM32_Programmer_CLI
#            m450_2v0 -> CMSIS-DAP + OpenOCD (M450 系列不是 ST-LINK，见 AI_RULES 6.2.2)
#   - Target: app（默认）/ boot；自动映射对应工程的 uvprojx 与 hex
#   - OpenOCD 探测顺序: -OpenOcd -> 环境变量 OPENOCD_EXE -> PATH -> 常见安装目录
#   - 退出码: 0=构建0 Error 且烧录校验成功; 1=参数/构建/烧录失败。
# ----------------------------------------------------------------------------
param(
  [ValidateSet('g5','m450_2v0')][string]$Board = 'g5',
  [ValidateSet('app','boot')][string]$Target = 'app',
  [ValidateSet('Inc','Full')][string]$Mode = 'Full',
  [switch]$SkipBuild,
  [string]$Hex,
  [string]$Programmer,
  [string]$OpenOcd,
  [int]$AdapterSpeed = 1000,
  [switch]$NoReset
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$buildScript = Join-Path $repoRoot 'tools\build.ps1'

$Boards = @{
  'g5' = @{
    Debugger = 'stlink'
    Targets = @{
      'app' = @{
        Project = 'MCU_Application\targetBoard_G5_TRI_A1_20260915\MDK-ARM\targetBoard_G5_TRI_A1_20260915.uvprojx'
        Hex     = 'MCU_Application\targetBoard_G5_TRI_A1_20260915\MDK-ARM\targetBoard_G5_TRI_A1_20260915\MCU_Application.hex'
      }
      'boot' = @{
        Project = 'MCU_Bootloader\targetBoard_G5_TRI_A1_20260915\MDK-ARM\targetBoard_G5_TRI_A1_20260915.uvprojx'
        Hex     = 'MCU_Bootloader\targetBoard_G5_TRI_A1_20260915\MDK-ARM\targetBoard_G5_TRI_A1_20260915\targetBoard_G5_TRI_A1_20260915.hex'
      }
    }
  }
  'm450_2v0' = @{
    Debugger = 'cmsis-dap'
    Targets = @{
      'app' = @{
        Project = 'MCU_Application\targetBoard_M450_RASPI_2V0\MDK-ARM\targetBoard_M450_RASPI_2V0.uvprojx'
        Hex     = 'MCU_Application\targetBoard_M450_RASPI_2V0\MDK-ARM\targetBoard_M450_RASPI_2V0\targetBoard_M450_RASPI_2V0.hex'
      }
      'boot' = @{
        Project = 'MCU_Bootloader\targetBoard_M450_RASPI_2V0\MDK-ARM\targetBoard_M450_RASPI_2V0.uvprojx'
        Hex     = 'MCU_Bootloader\targetBoard_M450_RASPI_2V0\MDK-ARM\targetBoard_M450_RASPI_2V0\targetBoard_M450_RASPI_2V0.hex'
      }
    }
  }
}

$boardCfg = $Boards[$Board]
$targetCfg = $boardCfg.Targets[$Target]
if (-not $targetCfg) {
  Write-Host "deploy: Board=$Board 不支持 Target=$Target" -ForegroundColor Red
  exit 1
}
$projectPath = Join-Path $repoRoot $targetCfg.Project
$defaultHex = Join-Path $repoRoot $targetCfg.Hex
Write-Host "deploy: Board=$Board Target=$Target Debugger=$($boardCfg.Debugger)"
if ($Target -eq 'boot') {
  Write-Host 'deploy: 注意：本次为 boot 区烧录（非平时 APP 升级）' -ForegroundColor Yellow
}

# 1) 构建(除非跳过)
if (-not $SkipBuild) {
  if (-not (Test-Path -LiteralPath $projectPath)) {
    Write-Host "deploy: 工程不存在 -> $projectPath" -ForegroundColor Red
    exit 1
  }
  & $buildScript -Mode $Mode -Project $projectPath
  if ($LASTEXITCODE -ne 0) { Write-Host 'deploy: 构建失败, 已中止烧录' -ForegroundColor Red; exit 1 }
}

# 2) 定位 hex
if (-not $Hex) { $Hex = $defaultHex }
if (-not (Test-Path -LiteralPath $Hex)) { Write-Host "deploy: hex 不存在 -> $Hex" -ForegroundColor Red; exit 1 }
$Hex = (Resolve-Path -LiteralPath $Hex).Path

# 3) 按板选择调试器与烧录后端
if ($boardCfg.Debugger -eq 'stlink') {
  # G5: ST-LINK + STM32_Programmer_CLI
  if (-not $Programmer) {
    if ($env:STM32_PROGRAMMER_CLI) {
      if (Test-Path -LiteralPath $env:STM32_PROGRAMMER_CLI) { $Programmer = $env:STM32_PROGRAMMER_CLI }
      else { Write-Host "deploy: 环境变量 STM32_PROGRAMMER_CLI 指向的文件不存在 -> $($env:STM32_PROGRAMMER_CLI)" -ForegroundColor Red; exit 1 }
    }
  }
  if (-not $Programmer) {
    $cmd = Get-Command STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue
    if ($cmd) { $Programmer = $cmd.Source }
    elseif (Test-Path -LiteralPath 'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe') {
      $Programmer = 'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe'
    }
  }
  if (-not $Programmer -or -not (Test-Path -LiteralPath $Programmer)) {
    Write-Host "deploy: 烧录工具不存在 -> $Programmer" -ForegroundColor Red
    exit 1
  }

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
}

# M450 系列: CMSIS-DAP + OpenOCD
function Resolve-OpenOcd {
  param([string]$Hint)
  if ($Hint) {
    if (Test-Path -LiteralPath $Hint) { return (Resolve-Path -LiteralPath $Hint).Path }
    return $null
  }
  if ($env:OPENOCD_EXE) {
    if (Test-Path -LiteralPath $env:OPENOCD_EXE) { return (Resolve-Path -LiteralPath $env:OPENOCD_EXE).Path }
    return $null
  }
  $cmd = Get-Command openocd.exe -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  $candidates = @(
    'C:\OpenOCD\bin\openocd.exe',
    'C:\Program Files\OpenOCD\bin\openocd.exe',
    'C:\Program Files (x86)\OpenOCD\bin\openocd.exe',
    'C:\xpack-openocd\bin\openocd.exe',
    'C:\ProgramData\chocolatey\bin\openocd.exe',
    'D:\OpenOCD\bin\openocd.exe',
    'D:\xpack-openocd\bin\openocd.exe',
    'D:\tools\openocd\bin\openocd.exe',
    'C:\tools\openocd\bin\openocd.exe'
  )
  foreach ($c in $candidates) {
    if (Test-Path -LiteralPath $c) { return $c }
  }
  return $null
}

$ocdExe = Resolve-OpenOcd -Hint $OpenOcd
if (-not $ocdExe) {
  Write-Host 'deploy: 未找到 OpenOCD（M450 系列通过 CMSIS-DAP + OpenOCD 烧录）' -ForegroundColor Red
  Write-Host 'deploy: 请安装 OpenOCD，或用 -OpenOcd <路径> 或环境变量 OPENOCD_EXE 指定 openocd.exe' -ForegroundColor Red
  exit 1
}

# OpenOCD Tcl 命令中用正斜杠并加花括号，避免 Windows 反斜杠转义与路径空格问题
$hexTcl = $Hex -replace '\\','/'
$programCmd = if ($NoReset) {
  "program {$hexTcl} verify exit"
} else {
  "program {$hexTcl} verify reset exit"
}
$ocdArgs = @(
  '-f','interface/cmsis-dap.cfg',
  '-c','transport select swd',
  '-f','target/stm32f4x.cfg',
  '-c',"adapter speed $AdapterSpeed",
  # target/stm32f4x.cfg 的 reset-init 会把 SWD 提到 8000 kHz；CMSIS-DAP 下易掉线（cannot read IDR），
  # 覆盖该事件保持用户指定速率（默认 1000 kHz）
  '-c',"stm32f4x.cpu configure -event reset-init { adapter speed $AdapterSpeed }",
  '-c',$programCmd
)
Write-Host "deploy: OpenOCD -> $ocdExe (CMSIS-DAP, SWD)"
$out = & $ocdExe @ocdArgs 2>&1
$ocdExit = $LASTEXITCODE
$outText = ($out | Out-String)
$out | Select-Object -Last 10 | ForEach-Object { Write-Host $_ }

$flashFailed = $outText -match '\*\*\s*(Programming|Verify) Failed\s*\*\*|Error:'
if (($ocdExit -eq 0) -and ($outText -match '\*\*\s*Verified OK\s*\*\*') -and (-not $flashFailed)) {
  Write-Host 'deploy: 烧录成功' -ForegroundColor Green
  exit 0
}
Write-Host 'deploy: 烧录失败, 请查看上方输出' -ForegroundColor Red
exit 1
