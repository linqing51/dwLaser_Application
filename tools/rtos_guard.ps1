# ----------------------------------------------------------------------------
# rtos_guard.ps1 - RTOS 栈/堆交付值的复核与恢复(解决 CubeMX 重新生成冲掉配置)
# 用法:
#   tools\rtos_guard.ps1            # 只检查, 有漂移返回 1
#   tools\rtos_guard.ps1 -Fix       # 按 sPlcRtosGuard.h 的交付值就地恢复(默认被 build.ps1 调用)
# 检查对象(每次 CubeMX GENERATE 都会被重写的生成文件与 .ioc):
#   MCU_Application\targetBoard_G5_TRI_A1_20260915\<工程>.ioc   FreeRTOS 参数与三个任务栈
#     Core\Inc\FreeRTOSConfig.h                                 堆/最小栈/定时器栈/栈溢出检测/任务名长度
#     Core\Src\freertos.c                                       defaultTask/mainAppTask/cliTask 栈
#     USB_HOST\Target\usbh_conf.h                               USBH_PROCESS_STACK_SIZE
# 事实源: MCU_Application\sPlcPort\sPlcRtosGuard.h 的 RTOS_GUARD_* 宏;
#         该头文件同时用 #error 在做编译期拦截, 本脚本负责拦不到的那几处。
# 退出码: 0=全部符合(或已修复), 1=存在漂移且未 -Fix / 无法修复。
# ----------------------------------------------------------------------------
param(
  [switch]$Fix,
  [string]$Board = 'targetBoard_G5_TRI_A1_20260915'
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$boardDir = Join-Path $repoRoot ('MCU_Application\' + $Board)
$guardHdr = Join-Path $repoRoot 'MCU_Application\sPlcPort\sPlcRtosGuard.h'
$iocPath = Join-Path $boardDir ($Board + '.ioc')
$cfgPath = Join-Path $boardDir 'Core\Inc\FreeRTOSConfig.h'
$freertosPath = Join-Path $boardDir 'Core\Src\freertos.c'
$usbhConfPath = Join-Path $boardDir 'USB_HOST\Target\usbh_conf.h'

# ---- 从事实源读出交付值 -----------------------------------------------------
function Get-GuardNum {
  param([string]$Name)
  $txt = [System.IO.File]::ReadAllText($guardHdr)
  $m = [regex]::Match($txt, ('#define[ \t]+' + $Name + '[ \t]+([0-9]+)'))
  if (-not $m.Success) {
    Write-Host ("rtos_guard: 事实源缺少 {0} -> {1}" -f $Name, $guardHdr) -ForegroundColor Red
    exit 1
  }
  return [long]$m.Groups[1].Value
}
if (-not (Test-Path -LiteralPath $guardHdr)) {
  Write-Host ("rtos_guard: 找不到事实源头文件 -> {0}" -f $guardHdr) -ForegroundColor Red
  exit 1
}
$V = @{
  Heap     = Get-GuardNum 'RTOS_GUARD_HEAP_BYTES'
  Minimal  = Get-GuardNum 'RTOS_GUARD_MINIMAL_STACK_W'
  Timer    = Get-GuardNum 'RTOS_GUARD_TIMER_STACK_W'
  NameLen  = Get-GuardNum 'RTOS_GUARD_MAX_TASK_NAME_LEN'
  Overflow = Get-GuardNum 'RTOS_GUARD_CHECK_OVERFLOW'
  StkDef   = Get-GuardNum 'RTOS_GUARD_STACK_W_DEFAULT'
  StkApp   = Get-GuardNum 'RTOS_GUARD_STACK_W_MAINAPP'
  StkCli   = Get-GuardNum 'RTOS_GUARD_STACK_W_CLI'
  Usbh     = Get-GuardNum 'RTOS_GUARD_USBH_STACK_BYTES'
}

# ---- 文件读写(保留 BOM 与原有换行) ----------------------------------------
$cache = @{}
function Get-Doc {
  param([string]$Path)
  if ($cache.ContainsKey($Path)) { return $cache[$Path] }
  if (-not (Test-Path -LiteralPath $Path)) {
    Write-Host ("rtos_guard: 找不到文件 -> {0}" -f $Path) -ForegroundColor Red
    exit 1
  }
  $bytes = [System.IO.File]::ReadAllBytes($Path)
  $hasBom = ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF)
  $text = if ($hasBom) { [System.Text.Encoding]::UTF8.GetString($bytes, 3, $bytes.Length - 3) } else { [System.Text.Encoding]::UTF8.GetString($bytes) }
  $doc = [pscustomobject]@{ Path = $Path; Text = $text; Bom = $hasBom; Dirty = $false }
  $cache[$Path] = $doc
  return $doc
}
function Save-Doc {
  param($Doc)
  if (-not $Doc.Dirty) { return }
  [System.IO.File]::WriteAllText($Doc.Path, $Doc.Text, (New-Object System.Text.UTF8Encoding($Doc.Bom)))
  $Doc.Dirty = $false
}

$script:drift = 0
$script:fixed = 0

function Format-Rel {
  param([string]$Path)
  return $Path.Substring($repoRoot.Length + 1)
}

# 单值同步: 正则里第 Group 个捕获组必须是数字
function Sync-Value {
  param(
    [string]$Label,
    [string]$Path,
    [string]$Pattern,
    [long]$Expected,
    [int]$Group = 1,
    [int]$Count = 1
  )
  $doc = Get-Doc $Path
  $m = [regex]::Match($doc.Text, $Pattern)
  if (-not $m.Success) {
    $script:drift++
    Write-Host ("rtos_guard: MISS  {0} (pattern not found in {1})" -f $Label, (Format-Rel $Path)) -ForegroundColor Red
    return
  }
  $cur = [long]$m.Groups[$Group].Value
  if ($cur -eq $Expected) {
    Write-Host ("rtos_guard: ok    {0} = {1}" -f $Label, $cur) -ForegroundColor DarkGray
    return
  }
  $script:drift++
  if (-not $Fix) {
    Write-Host ("rtos_guard: DRIFT {0}: {1} -> 期望 {2} ({3})" -f $Label, $cur, $Expected, (Format-Rel $Path)) -ForegroundColor Yellow
    return
  }
  $g = $m.Groups[$Group]
  $doc.Text = $doc.Text.Substring(0, $g.Index) + [string]$Expected + $doc.Text.Substring($g.Index + $g.Length)
  $doc.Dirty = $true
  $script:fixed++
  Write-Host ("rtos_guard: FIX   {0}: {1} -> {2} ({3})" -f $Label, $cur, $Expected, (Format-Rel $Path)) -ForegroundColor Green
}

# ---- 检查 1: .ioc 的 FreeRTOS 参数 -----------------------------------------
Sync-Value -Label '.ioc configTOTAL_HEAP_SIZE'        -Path $iocPath -Pattern '(?m)^FREERTOS\.configTOTAL_HEAP_SIZE=([0-9]+)'        -Expected $V.Heap
Sync-Value -Label '.ioc configMINIMAL_STACK_SIZE'     -Path $iocPath -Pattern '(?m)^FREERTOS\.configMINIMAL_STACK_SIZE=([0-9]+)'     -Expected $V.Minimal

# ---- 检查 2: .ioc 的三个任务栈(Tasks01 里第 2 个字段是栈, 单位字) ---------
Sync-Value -Label '.ioc Tasks01 defaultTask 栈(字)'   -Path $iocPath -Pattern '(?m)^FREERTOS\.Tasks01=[^\r\n]*?defaultTask,([0-9]+),([0-9]+),' -Expected $V.StkDef -Group 2
Sync-Value -Label '.ioc Tasks01 mainAppTask 栈(字)'   -Path $iocPath -Pattern '(?m)^FREERTOS\.Tasks01=[^\r\n]*?mainAppTask,([0-9]+),([0-9]+),' -Expected $V.StkApp -Group 2
Sync-Value -Label '.ioc Tasks01 cliTask 栈(字)'       -Path $iocPath -Pattern '(?m)^FREERTOS\.Tasks01=[^\r\n]*?cliTask,([0-9]+),([0-9]+),'   -Expected $V.StkCli -Group 2

# ---- 检查 3: .ioc 里三个"必须显式声明"的 FreeRTOS 参数缺不缺 ---------------
function Sync-IocKey {
  param([string]$Key, [long]$Expected)
  $doc = Get-Doc $iocPath
  $pattern = '(?m)^FREERTOS\.' + [regex]::Escape($Key) + '=([0-9]+)'
  $m = [regex]::Match($doc.Text, $pattern)
  if ($m.Success -and ([long]$m.Groups[1].Value -eq $Expected)) {
    Write-Host ("rtos_guard: ok    .ioc {0} = {1}" -f $Key, $Expected) -ForegroundColor DarkGray
    return
  }
  $script:drift++
  if (-not $Fix) {
    Write-Host ("rtos_guard: DRIFT .ioc {0} 缺失或不是 {1}" -f $Key, $Expected) -ForegroundColor Yellow
    return
  }
  if ($m.Success) {
    $g = $m.Groups[1]
    $doc.Text = $doc.Text.Substring(0, $g.Index) + [string]$Expected + $doc.Text.Substring($g.Index + $g.Length)
  } else {
    # 追加键 + 把键名登记进 IPParameters, 否则 CubeMX 不会把它写进 FreeRTOSConfig.h
    $nl = if ($doc.Text.Contains("`r`n")) { "`r`n" } else { "`n" }
    if (-not $doc.Text.EndsWith($nl)) { $doc.Text += $nl }
    $doc.Text += ('FREERTOS.{0}={1}{2}' -f $Key, $Expected, $nl)
    $ip = [regex]::Match($doc.Text, '(?m)^FREERTOS\.IPParameters=([^\r\n]*)')
    if ($ip.Success) {
      $tokens = $ip.Groups[1].Value -split ','
      if ($tokens -notcontains $Key) {
        $newList = ($tokens + $Key) -join ','
        $g = $ip.Groups[1]
        $doc.Text = $doc.Text.Substring(0, $g.Index) + $newList + $doc.Text.Substring($g.Index + $g.Length)
      }
    }
  }
  $doc.Dirty = $true
  $script:fixed++
  Write-Host ("rtos_guard: FIX   .ioc {0} -> {1}" -f $Key, $Expected) -ForegroundColor Green
}
Sync-IocKey -Key 'configCHECK_FOR_STACK_OVERFLOW' -Expected $V.Overflow
Sync-IocKey -Key 'configTIMER_TASK_STACK_DEPTH'   -Expected $V.Timer
Sync-IocKey -Key 'configMAX_TASK_NAME_LEN'        -Expected $V.NameLen

# ---- 检查 4: Core/Inc/FreeRTOSConfig.h(与 sPlcRtosGuard.h 的 #error 同源) --
Sync-Value -Label 'FreeRTOSConfig configTOTAL_HEAP_SIZE'        -Path $cfgPath -Pattern '(?m)^#define[ \t]+configTOTAL_HEAP_SIZE[ \t]+[^\r\n]*?([0-9]+)[^0-9\r\n]*\r?$'        -Expected $V.Heap
Sync-Value -Label 'FreeRTOSConfig configMINIMAL_STACK_SIZE'     -Path $cfgPath -Pattern '(?m)^#define[ \t]+configMINIMAL_STACK_SIZE[ \t]+[^\r\n]*?([0-9]+)[^0-9\r\n]*\r?$'     -Expected $V.Minimal
Sync-Value -Label 'FreeRTOSConfig configMAX_TASK_NAME_LEN'      -Path $cfgPath -Pattern '(?m)^#define[ \t]+configMAX_TASK_NAME_LEN[ \t]+[^\r\n]*?([0-9]+)[^0-9\r\n]*\r?$'      -Expected $V.NameLen
Sync-Value -Label 'FreeRTOSConfig configTIMER_TASK_STACK_DEPTH' -Path $cfgPath -Pattern '(?m)^#define[ \t]+configTIMER_TASK_STACK_DEPTH[ \t]+[^\r\n]*?([0-9]+)[^0-9\r\n]*\r?$' -Expected $V.Timer
Sync-Value -Label 'FreeRTOSConfig configCHECK_FOR_STACK_OVERFLOW' -Path $cfgPath -Pattern '(?m)^#define[ \t]+configCHECK_FOR_STACK_OVERFLOW[ \t]+[^\r\n]*?([0-9]+)[^0-9\r\n]*\r?$' -Expected $V.Overflow

# ---- 检查 5: Core/Src/freertos.c 的三个任务属性(栈以 "N * 4" 字节写) ------
Sync-Value -Label 'freertos.c defaultTask 栈(字)'  -Path $freertosPath -Pattern '(?s)\.name = "defaultTask",\s*\.stack_size = ([0-9]+) \* 4' -Expected $V.StkDef
Sync-Value -Label 'freertos.c mainAppTask 栈(字)'  -Path $freertosPath -Pattern '(?s)\.name = "mainAppTask",\s*\.stack_size = ([0-9]+) \* 4' -Expected $V.StkApp
Sync-Value -Label 'freertos.c cliTask 栈(字)'      -Path $freertosPath -Pattern '(?s)\.name = "cliTask",\s*\.stack_size = ([0-9]+) \* 4'     -Expected $V.StkCli

# ---- 检查 6: USB_HOST/Target/usbh_conf.h 的 USBH 任务栈(字节) -------------
Sync-Value -Label 'usbh_conf USBH_PROCESS_STACK_SIZE(字节)' -Path $usbhConfPath -Pattern '(?m)^[ \t]*#define[ \t]+USBH_PROCESS_STACK_SIZE[ \t]+[^\r\n]*?([0-9]+)\)' -Expected $V.Usbh

# ---- 落盘与汇总 -------------------------------------------------------------
foreach ($doc in $cache.Values) { Save-Doc $doc }

$unfixed = $script:drift - $script:fixed
if ($script:drift -eq 0) {
  Write-Host 'rtos_guard: 全部符合交付值, 0 漂移' -ForegroundColor DarkGray
  exit 0
}
if ($Fix) {
  # 审计 TOOL-02: 原实现 -Fix 只要修过任何一项就 exit 0, 把 MISS 类(模式未命中, 无法自动修复,
  # 等于该参数完全没被校验到)一起吞掉。只有"全部漂移都修掉了"才算成功
  if ($unfixed -gt 0) {
    Write-Host ("rtos_guard: 已恢复 {0} 项, 仍有 {1} 项无法自动修复(MISS/越界), 判定失败" -f $script:fixed, $unfixed) -ForegroundColor Red
    exit 1
  }
  Write-Host ("rtos_guard: 已恢复 {0} 项(被 CubeMX 重新生成冲掉), 请复核 git diff 后再提交" -f $script:fixed) -ForegroundColor Green
  exit 0
}
Write-Host 'rtos_guard: 存在漂移, 用 tools\rtos_guard.ps1 -Fix 恢复' -ForegroundColor Yellow
exit 1
