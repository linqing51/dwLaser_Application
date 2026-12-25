# ----------------------------------------------------------------------------
# build.ps1 - 活跃工程构建入口（增量/全量），自动规避 C3904U 伪失败
# 用法:
#   tools\build.ps1              # 增量构建(只编改动文件, 秒级), 日常迭代用
#   tools\build.ps1 -Mode Full   # 全量 Rebuild + 出 hex, 交付前用
#   tools\build.ps1 -Mode Full -Retry 3
# 说明:
#   - UV4 路径按 环境变量 KEIL_UV4 -> PATH -> 注册表 -> 常见安装目录 探测, 不写死机器路径;
#   - 必须用 -WorkingDirectory 指向 MDK-ARM, 否则 AC5 会报 C3904U(找不到 .i 临时文件);
#   - 偶发 C3904U 自动重试(默认 2 次), 重试仍失败才算失败;
#   - 构建前自动跑 tools\rtos_guard.ps1 -Fix: CubeMX 重新生成会把 FreeRTOSConfig.h/
#     freertos.c/usbh_conf.h/.ioc 里按实测水位调过的栈/堆冲回默认, 这里先复核并按
#     sPlcRtosGuard.h 的交付值恢复(有改动会打印 FIX 行), 避免"缩栈上线";
#   - 退出码: 0=0 Error, 1=有 Error 或构建失败。
# ----------------------------------------------------------------------------
param(
  [ValidateSet('Inc', 'Full')][string]$Mode = 'Inc',
  [string]$Project,
  [int]$Retry = 2,
  [string]$Uv4,
  [switch]$NoGuard   # 跳过 CubeMX 栈/堆守卫(仅排障用; 正常构建不要用)
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$boardDir = Join-Path $repoRoot 'MCU_Application\targetBoard_G5_TRI_A1_20260915'
$mdkDir = Join-Path $boardDir 'MDK-ARM'

if (-not $Project) {
  $Project = Join-Path $mdkDir 'targetBoard_G5_TRI_A1_20260915.uvprojx'
}
# -Project 允许相对路径, 但要相对仓库根解析; 且必须转成绝对路径再交给 UV4:
# UV4 的 -r/-b 是相对"自身当前目录"解析工程, Start-Process 的 -WorkingDirectory 不保证生效,
# 传相对路径会静默不生成日志(看起来像构建失败)。
if (-not [System.IO.Path]::IsPathRooted($Project)) {
  $Project = Join-Path $repoRoot $Project
}
if (-not (Test-Path -LiteralPath $Project)) {
  Write-Error "build: project not found -> $Project"
  exit 1
}
$Project = (Resolve-Path -LiteralPath $Project).Path
# 日志与构建目录跟随实际工程(多板共用本脚本时, M450 的日志不再落到 G5 的 build_logs 下)
$mdkDir = Split-Path -Parent $Project

function Find-Uv4 {
  param([string]$Hint)
  if ($Hint) {
    if (Test-Path -LiteralPath $Hint) { return $Hint }
    Write-Error "build: -Uv4 not found -> $Hint"
    exit 1
  }
  if ($env:KEIL_UV4 -and (Test-Path -LiteralPath $env:KEIL_UV4)) { return $env:KEIL_UV4 }
  $cmd = Get-Command UV4.exe -ErrorAction SilentlyContinue
  if ($cmd) { return $cmd.Source }
  foreach ($base in @('HKLM:\SOFTWARE\Keil\Products\MDK', 'HKLM:\SOFTWARE\WOW6432Node\Keil\Products\MDK')) {
    try {
      $p = (Get-ItemProperty -LiteralPath $base -ErrorAction Stop).Path
      if ($p) {
        $cand = Join-Path $p 'UV4\UV4.exe'
        if (Test-Path -LiteralPath $cand) { return $cand }
      }
    } catch { }
  }
  foreach ($cand in @('C:\Keil_v5\UV4\UV4.exe', 'C:\Keil\UV4\UV4.exe', 'D:\Keil_v5\UV4\UV4.exe')) {
    if (Test-Path -LiteralPath $cand) { return $cand }
  }
  Write-Error 'build: UV4.exe not found. Set $env:KEIL_UV4 or pass -Uv4 <path>.'
  exit 1
}

$uv4Exe = Find-Uv4 -Hint $Uv4
$logDir = Join-Path $mdkDir 'build_logs'

# ---- CubeMX 栈/堆守卫: 先复核并恢复交付值, 再交给 UV4 ----------------------
if (-not $NoGuard) {
  $guardScript = Join-Path $repoRoot 'tools\rtos_guard.ps1'
  if (Test-Path -LiteralPath $guardScript) {
    & $guardScript -Fix
    if ($LASTEXITCODE -ne 0) {
      Write-Host 'build: RTOS 栈/堆守卫失败(生成文件与 sPlcRtosGuard.h 不符), 已中止构建' -ForegroundColor Red
      exit 1
    }
  } else {
    Write-Host ("build: 未找到 {0}, 跳过 RTOS 守卫" -f $guardScript) -ForegroundColor Yellow
  }
}
if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Path $logDir | Out-Null }

# -r=全量 Rebuild, -b=增量 Build
$argBuild = if ($Mode -eq 'Full') { '-r' } else { '-b' }
$attempt = 0
$log = $null
$ok = $false

while ($attempt -le $Retry) {
  $attempt++
  $stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
  $log = Join-Path $logDir ('build_{0}_{1}.log' -f $Mode.ToLower(), $stamp)
  $proc = Start-Process -FilePath $uv4Exe -WorkingDirectory $mdkDir `
    -ArgumentList @($argBuild, $Project, '-j0', '-o', $log) -Wait -PassThru
  $text = if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log -Raw } else { '' }

  if ($text -match 'C3904U') {
    Write-Host ("build: transient C3904U on attempt {0}, retrying..." -f $attempt) -ForegroundColor Yellow
    Start-Sleep -Milliseconds 800
    continue
  }
  $ok = $true
  break
}

$text = if ($log -and (Test-Path -LiteralPath $log)) { Get-Content -LiteralPath $log -Raw } else { '' }
if (-not $ok) {
  Write-Host ("build: FAILED after {0} attempts (C3904U not cleared). log={1}" -f $attempt, $log) -ForegroundColor Red
  exit 1
}

# 审计 TOOL-01: 下方判据原本只认日志里的 "N Error(s)", 三条路径会假绿——
#   ① UV4 根本没生成日志(路径/工程/许可证问题) → $text='' → 无 error → exit 0
#   ② 日志被清空或链接未跑完 → 没有 Program Size 行, 却无 error → exit 0
#   ③ UV4 以 >=2 退出(参数错误/工程打不开)但没写 error 行 → 从未读 $proc.ExitCode
if (-not $log -or -not (Test-Path -LiteralPath $log)) {
  Write-Host ("build: 未生成构建日志, 判定失败(勿当成功): {0}" -f $log) -ForegroundColor Red
  exit 1
}
if ([string]::IsNullOrWhiteSpace($text) -or $text -notmatch 'Program Size:') {
  Write-Host ("build: 日志无 Program Size 行(链接未完成或被清空), 判定失败: {0}" -f $log) -ForegroundColor Red
  exit 1
}
if ($proc -and ($proc.ExitCode -ge 2)) {
  # UV4 语义: 0=无错误无警告, 1=有警告, >=2=构建失败
  Write-Host ("build: UV4 退出码 {0} (>=2 为失败), log={1}" -f $proc.ExitCode, $log) -ForegroundColor Red
  exit 1
}

$summary = ($text -split "`r?`n" | Where-Object { $_ -match 'Error\(s\),' } | Select-Object -Last 1)
$sizeLine = ($text -split "`r?`n" | Where-Object { $_ -match 'Program Size:' } | Select-Object -Last 1)
$errors = @($text -split "`r?`n" | Where-Object { $_ -match ':\s*error:\s*#' })

# 变体标识(双固件): 打印本板当前选中的激光器型号宏与 CONFIG_VARIANT_NAME/位图,
# 防止"编出来的是哪一路"只存在于 AppConfig.h 的注释里(见 Doc/G5配置与双固件方案.md 4.5)
$variant = 'unknown'
$cfgApp = Join-Path $repoRoot 'MCU_Application\config\G5_TRI_A1_20260915\AppConfig.h'
if (Test-Path -LiteralPath $cfgApp) {
  $cfgTxt = [System.IO.File]::ReadAllText($cfgApp)
  $mm = [regex]::Match($cfgTxt, '(?m)^\s*#define\s+(MODLE_\w+)')
  if ($mm.Success) {
    # 变体名/位图按“该型号所属的 #if/#elif defined(<型号>) 分支”定位,
    # 不能从型号宏位置往后找第一个(那是别的分支的名字)
    # 同一型号宏可能出现在多处 #if/#elif(波长配置块与变体块各一处): 必须挑"带 CONFIG_VARIANT_NAME 的那一段",
    # 否则会从先出现的块往后找, 读到另一个变体的名字(0xA7 曾因此打印成 1470-15W)
    $model = $mm.Groups[1].Value
    $start = -1
    foreach ($br in [regex]::Matches($cfgTxt, ('#(?:if|elif)\s+defined\s*\(\s*' + $model + '\s*\)'))) {
      $chunk = $cfgTxt.Substring($br.Index)
      $end = $chunk.IndexOf('#endif')
      if ($end -lt 0) { $end = $chunk.Length }
      if ($chunk.Substring(0, $end) -match 'CONFIG_VARIANT_NAME') { $start = $br.Index; break }
    }
    if ($start -lt 0) { $start = $mm.Index }
    $tail = $cfgTxt.Substring($start)
    $vn = [regex]::Match($tail, 'CONFIG_VARIANT_NAME\s+"([^"]+)"')
    $mk = [regex]::Match($tail, 'CONFIG_LASER_CH_MASK\s+(0[xX][0-9A-Fa-f]+|\d+)')
    $maskTxt = if ($mk.Success) { $mk.Groups[1].Value } else { '?' }
    $nameTxt = if ($vn.Success) { $vn.Groups[1].Value } else { '?' }
    $variant = ('{0} [variant={1} mask={2}]' -f $mm.Groups[1].Value, $nameTxt, $maskTxt)
  }
}
Write-Host ("build: mode={0} uv4={1}" -f $Mode, $uv4Exe)
Write-Host ("build: variant={0}" -f $variant)
if ($sizeLine) { Write-Host ("build: {0}" -f $sizeLine.Trim()) }
if ($summary) { Write-Host ("build: {0}" -f $summary.Trim()) } else { Write-Host 'build: no summary line found' -ForegroundColor Yellow }
if ($errors.Count -gt 0) {
  Write-Host 'build: errors:' -ForegroundColor Red
  $errors | Select-Object -First 20 | ForEach-Object { Write-Host ("  {0}" -f $_.Trim()) -ForegroundColor Red }
}
Write-Host ("build: log={0}" -f $log)

if ($errors.Count -gt 0 -or $text -match '\b1 Error|Error\(s\)') {
  if ($text -match '(\d+) Error\(s\)') {
    if ([int]$Matches[1] -gt 0) { exit 1 }
  } elseif ($errors.Count -gt 0) { exit 1 }
}
exit 0
