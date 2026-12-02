# ----------------------------------------------------------------------------
# ctx.ps1 - 一条命令汇总"开工前要确认的项目现状"，替代多轮探索式 grep
# 用法: tools\ctx.ps1            # 默认只输出最近 1 次构建
#       tools\ctx.ps1 -Builds 3  # 最近 3 次构建
# 输出: 仓库状态 / 工程与工具 / 关键宏 / 关键页面ID / CLI 命令 / 最近构建 / 未提交文件
# 说明: 只读，不改任何文件；某段找不到时给 WARN 而不是报错退出。
# ----------------------------------------------------------------------------
param([int]$Builds = 1)

$ErrorActionPreference = 'Continue'
$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $repoRoot
$boardDir = Join-Path $repoRoot 'MCU_Application\targetBoard_G5_TRI_A1_20260915'

function Section([string]$title) {
  Write-Host ''
  Write-Host ("== {0} ==" -f $title) -ForegroundColor Cyan
}
function ShowHits([string]$path, [string]$pattern, [int]$max = 12) {
  if (-not (Test-Path -LiteralPath $path)) { Write-Host ("  WARN missing: {0}" -f $path) -ForegroundColor Yellow; return }
  $hits = Select-String -LiteralPath $path -Pattern $pattern -ErrorAction SilentlyContinue
  if (-not $hits) { Write-Host ("  WARN no match in {0}" -f (Split-Path -Leaf $path)) -ForegroundColor Yellow; return }
  $hits | Select-Object -First $max | ForEach-Object { Write-Host ("  {0}:{1}: {2}" -f (Split-Path -Leaf $_.Path), $_.LineNumber, $_.Line.Trim()) }
}

Section 'git'
Write-Host ("  branch : {0}" -f (git rev-parse --abbrev-ref HEAD))
$ab = git rev-list --left-right --count 'origin/master...HEAD' 2>$null
if ($ab) {
  $p = $ab -split "`t"
  Write-Host ("  vs origin/master : behind {0} / ahead {1}" -f $p[0], $p[1])
} else {
  Write-Host '  vs origin/master : WARN no upstream info' -ForegroundColor Yellow
}
Write-Host '  last commits:'
git log --oneline -3 | ForEach-Object { Write-Host ("    {0}" -f $_) }
$dirty = @(git -c core.quotepath=false status --porcelain)
Write-Host ("  dirty files: {0}" -f $dirty.Count)

Section '工程与工具链'
$proj = Join-Path $boardDir 'MDK-ARM\targetBoard_G5_TRI_A1_20260915.uvprojx'
Write-Host ("  project : {0} ({1})" -f $proj, (Test-Path -LiteralPath $proj))
$uv4 = $env:KEIL_UV4
if (-not $uv4) {
  $cmd = Get-Command UV4.exe -ErrorAction SilentlyContinue
  if ($cmd) { $uv4 = $cmd.Source }
}
if (-not $uv4) {
  foreach ($c in @('C:\Keil_v5\UV4\UV4.exe', 'C:\Keil\UV4\UV4.exe', 'D:\Keil_v5\UV4\UV4.exe')) {
    if (Test-Path -LiteralPath $c) { $uv4 = $c; break }
  }
}
if ($uv4) { Write-Host ("  UV4     : {0}" -f $uv4) } else { Write-Host '  UV4     : WARN not found (set $env:KEIL_UV4)' -ForegroundColor Yellow }
Write-Host ("  gen head: {0}" -f (Test-Path -LiteralPath (Join-Path $repoRoot 'MCU_Application\config\version_generated.h')))

Section '关键宏'
$cfg = Join-Path $repoRoot 'MCU_Application\config\G5_TRI_A1_20260915'
ShowHits (Join-Path $cfg 'AppConfig.h') 'CONFIG_TREATMENT_NAME_LEN|CONFIG_GDDC_UART_BAUDRATE\b|CONFIG_GDDC_UART_BAUDRATE_MIN|CONFIG_GDDC_UART_BAUDRATE_MAX|CONFIG_DEBUG_UART_BAUDRATE'
ShowHits (Join-Path $cfg 'sPlcConfig.h') '^#define (CONFIG_MR_SIZE|CONFIG_DM_SIZE|CONFIG_R_SIZE|DM_START|DM_TREATMENT_NUM|DM_TREATMENT_PATIENT_NUM|DM_TREATMENT_NEXT_ID|DM_HMI_BAUD_100)\b'
ShowHits (Join-Path $cfg 'CliConfig.h') 'CONFIG_CLI_CMD_TABLE_SIZE'
ShowHits (Join-Path $repoRoot 'MCU_Application\MainApp\treatment.h') 'PATIENT_ID_LIMIT|PATIENT_AGE_LIMIT|TREATMENT_NAME_SIZE|TREATMENT_PHYSICAL_PATIENT_CAP'

Section '关键页面 ID'
ShowHits (Join-Path $repoRoot 'MCU_Application\MainApp\dcHmiRes.h') 'define GDDC_PAGE_(LIST_TREATMENT|LIST_RECORD|OPERATOR_USB|VERIFY_TREATMENT_NEW|VERIFY_TREATMENT_USER|READY)\s' 8

Section 'CLI 产品命令'
$cli = Join-Path $repoRoot 'MCU_Application\sPlcPort\sPlcCli.c'
if (Test-Path -LiteralPath $cli) {
  $names = @(Select-String -LiteralPath $cli -Pattern '^\s{4}"([a-z_0-9]+)"' | ForEach-Object { $_.Matches[0].Groups[1].Value })
  Write-Host ("  count={0}" -f $names.Count)
  Write-Host ("  {0}" -f ($names -join ' '))
} else { Write-Host '  WARN sPlcCli.c missing' -ForegroundColor Yellow }

Section '最近构建'
$logDir = Join-Path $boardDir 'MDK-ARM\build_logs'
if (Test-Path -LiteralPath $logDir) {
  $logs = Get-ChildItem -LiteralPath $logDir -Filter *.log | Sort-Object LastWriteTime -Descending | Select-Object -First $Builds
  foreach ($l in $logs) {
    $t = Get-Content -LiteralPath $l.FullName -Raw
    $sum = ($t -split "`r?`n" | Where-Object { $_ -match 'Error\(s\),' } | Select-Object -Last 1)
    $size = ($t -split "`r?`n" | Where-Object { $_ -match 'Program Size:' } | Select-Object -Last 1)
    Write-Host ("  {0}  {1}" -f $l.LastWriteTime.ToString('MM-dd HH:mm'), $l.Name)
    if ($size) { Write-Host ("    {0}" -f $size.Trim()) }
    if ($sum) { Write-Host ("    {0}" -f $sum.Trim()) }
  }
} else { Write-Host '  WARN build_logs missing' -ForegroundColor Yellow }

Section '未提交文件'
if ($dirty.Count -eq 0) { Write-Host '  (clean)' } else { $dirty | ForEach-Object { Write-Host ("  {0}" -f $_) } }

Write-Host ''
