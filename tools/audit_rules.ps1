# ----------------------------------------------------------------------------
# audit_rules.ps1 - 自编源码规则机检（把 AI_RULES 第 1/2/3/4/5/17 章里可机检的项固化）
# 用法:
#   tools\audit_rules.ps1             # 全量机检, 有违规退出码 1
#   tools\audit_rules.ps1 -ShowPass   # 额外打印通过的检查项
#   tools\audit_rules.ps1 -Json out.json
# 说明:
#   - 范围 = AI_RULES 第 13 章 13.1 维护集合内的自编源码:
#     主力板 G5(MainApp / sPlc / sPlcPort 根与其板级层 / config\G5_TRI_A1_20260915)
#     + RASPI 板级层(M450_RASPI_2V0 与 CORE_6M3S_JL_FC_1470_1940 已在 sPlcPort 递归内;
#       config\LYPE_2V0_M450 与 config\6M3S_JL_FC 单列): 2026-12-08 所有者定案纳入机检;
#     第三方库(Drivers / Middlewares / CMSIS)与 CubeMX 生成文件仍不纳入;
#   - BOM 口径(2026-12-18 所有者定案, 严格; AI_RULES 第 4 章第 2 条): 扫描根内自编 .c/.h
#     一律带 BOM, 缺 BOM 即记违规, 不设欠账白名单; 既有无 BOM 文件不做批量转换, 改动时即时补 BOM;
#     扫描范围与排除项(第三方库 / CubeMX 生成文件)不因该口径变化;
#   - 文档编码口径(AI_RULES 第 4 章第 5 条, 2026-12-06 起): 现行规则与工作文档(.md)一律
#     UTF-8 无 BOM + CRLF; 历史归档与审核报告类保持原状、不做批量转换, 故本项只机检脚本内
#     显式白名单(docRuleFiles), 不按通配扫全仓 .md, 避免把归档/报告类按违规误报;
#     新增现行文档须登记白名单, 由现行转归档后须从白名单移除(腐烂检测判违规);
#     唯一例外(2027-01-02 所有者定案): 缺陷台账 软件缺陷列表.md 按"带 BOM + CRLF"判(docBomRequired 列表);
#   - 只能判"可机检项"（编码、字符、缩进、注释形态、未完成标记、CLI 基线命令、工程引用存在性）,
#     页面流程、门控放行集合、时序与断电原子性仍需上板/人工复核, 本脚本不替代;
#   - 第 18 项 UVPROJX: 维护集合内 .uvprojx 的 FilePath 存在性机检(2026-12-19 落地,
#     第四轮复核附录 B 第 10 项); 所有者裁决欠账走脚本内基线, 新增失效机械拦截;
#   - 退出码: 0=全部通过, 1=存在违规, 2=环境/参数错误。
# ----------------------------------------------------------------------------
param(
  [switch]$ShowPass,
  [string]$Json
)

$ErrorActionPreference = 'Stop'

# 版本守卫: 本脚本含中文且按 PowerShell 7 编写; 5.1 对无 BOM 的 UTF-8 会按 GBK 误读而解析失败
if ($PSVersionTable.PSVersion.Major -lt 7) {
  Write-Host 'audit_rules: 本脚本需要 PowerShell 7 运行，请改用 pwsh（pwsh tools\audit_rules.ps1）。' -ForegroundColor Yellow
  Write-Host 'audit_rules: PowerShell 7 or newer is required; run this script with pwsh.'
  exit 2
}

$repoRoot = Split-Path -Parent $PSScriptRoot
$scanDirs = @(
  'MCU_Application\MainApp',
  'MCU_Application\sPlc',
  'MCU_Application\sPlcPort',
  'MCU_Application\config\G5_TRI_A1_20260915',
  'MCU_Application\config\LYPE_2V0_M450',
  'MCU_Application\config\6M3S_JL_FC'
)
# 2026-12-08: 维护集合内的 RASPI 板级层不再排除(所有者定案: 纳入机检)。
# 需要排除时只按“独立路径段”追加停维护板层, 并同步登记到工程质量门 6.1;
# 不要写目录名前缀, 以免误伤 CORE_6M3S_JL_FC_1470_1940 这类共用名目录。
$excludeSegments = @()

$files = New-Object System.Collections.Generic.List[object]
foreach ($d in $scanDirs) {
  $full = Join-Path $repoRoot $d
  if (-not (Test-Path -LiteralPath $full)) { continue }
  Get-ChildItem -LiteralPath $full -Recurse -File | Where-Object { $_.Extension -eq '.c' -or $_.Extension -eq '.h' } | ForEach-Object {
    $rel = $_.FullName.Substring($repoRoot.Length).TrimStart('\')
    $wrapped = '\' + $rel + '\'
    $skip = $false
    foreach ($seg in $excludeSegments) { if ($wrapped -like ('*' + $seg + '*')) { $skip = $true } }
    if (-not $skip) { $files.Add($_) }
  }
}

if ($files.Count -eq 0) {
  Write-Host 'audit: 未找到自编源码, 请确认在仓库根目录或 tools 下执行'
  exit 2
}

$findings = New-Object System.Collections.Generic.List[object]
function Add-Finding {
  param([string]$Check, [string]$Path, [int]$Line, [string]$Message)
  $findings.Add([pscustomobject]@{ Check = $Check; Path = $Path; Line = $Line; Message = $Message })
}

# 取一行的“代码部分”: 去掉行尾注释(// 及之后), 保留字符串内容, 用于判字符串里是否有非 ASCII
function Get-CodePart {
  param([string]$Line)
  $sb = New-Object System.Text.StringBuilder
  $inString = $false
  for ($i = 0; $i -lt $Line.Length; $i++) {
    $c = $Line[$i]
    if ($inString) {
      [void]$sb.Append($c)
      if ($c -eq '\') { if ($i + 1 -lt $Line.Length) { $i++; [void]$sb.Append($Line[$i]) } continue }
      if ($c -eq '"') { $inString = $false }
      continue
    }
    if ($c -eq '"') { $inString = $true; [void]$sb.Append($c); continue }
    if ($c -eq '/' -and $i + 1 -lt $Line.Length -and $Line[$i + 1] -eq '/') { break }
    [void]$sb.Append($c)
  }
  return $sb.ToString()
}

$utf8Strict = New-Object System.Text.UTF8Encoding($false, $true)
$controlAllman = 0
$eofNewline = 0
$bomMissing = 0
$invisible = 0
$tabIndent = 0
$blockComment = 0
$trailingWs = 0
$todoMark = 0
$nonAsciiLiteral = 0
$headerMissing = 0

foreach ($f in $files) {
  $rel = $f.FullName.Substring($repoRoot.Length).TrimStart('\')
  $bytes = [System.IO.File]::ReadAllBytes($f.FullName)

  # 1) UTF-8 BOM
  if (-not ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF)) {
    Add-Finding 'BOM' $rel 0 '缺少 UTF-8 BOM(自编 .c/.h 一律带 BOM)'
    $bomMissing++
  }

  # 2) 严格 UTF-8 解码
  try { $text = $utf8Strict.GetString($bytes) }
  catch {
    Add-Finding 'ENC' $rel 0 '不是合法 UTF-8(可能是 GBK/ANSI)'
    continue
  }
  if ($text.Length -gt 0 -and $text[0] -eq [char]0xFEFF) { $text = $text.Substring(1) }

  # 3) 文件尾换行
  if (-not $text.EndsWith("`n")) {
    Add-Finding 'EOF' $rel 0 '文件末尾缺换行(会触发 AC5 #1-D)'
    $eofNewline++
  }

  # 4) 文件头编码约定注释
  $headText = ($text -split "`r`n|`n" | Select-Object -First 6) -join "`n"
  if ($headText.IndexOf('文件编码约定') -lt 0) {
    Add-Finding 'HEADER' $rel 0 '文件头缺“文件编码约定”注释'
    $headerMissing++
  }

  $lines = $text -split "`r`n|`n"
  for ($i = 0; $i -lt $lines.Count; $i++) {
    $ln = $i + 1
    $line = $lines[$i]

    # 5) 不可见/易混字符(零宽、不换行空格、全角空格) + C0 控制字符(换行/制表符除外)
    if ($line -match '[\u200B-\u200F\u00A0\u3000\u0000-\u0008\u000B\u000C\u000E-\u001F]') {
      Add-Finding 'INVISIBLE' $rel $ln '含零宽/不换行空格/全角空格或 C0 控制字符等不可见字符'
      $invisible++
    }

    # 6) 行首 Tab 缩进
    if ($line -match '^[ ]*\t') {
      Add-Finding 'TAB' $rel $ln '行首使用 Tab 缩进(只允许 2 空格)'
      $tabIndent++
    }

    # 7) 行尾空白
    if ($line.Length -gt 0 -and $line -match '[ \t]+$') {
      Add-Finding 'TRAILWS' $rel $ln '行尾有多余空白'
      $trailingWs++
    }

    # 8) 块注释(注释只用 //)
    if (($line.TrimStart().StartsWith('//') -eq $false) -and ($line -match '(?<![/])/\*')) {
      Add-Finding 'BLOCKCOMMENT' $rel $ln '出现 /* */ 块注释(注释只用 //)'
      $blockComment++
    }

    # 9) 未完成标记
    if ($line -match 'TODO|FIXME|HACK') {
      Add-Finding 'TODO' $rel $ln '残留 TODO/FIXME/HACK 未完成标记'
      $todoMark++
    }

    # 10) 字符串字面量里的非 ASCII(显示文本必须英文)
    $code = Get-CodePart -Line $line
    if ($code.IndexOf('"') -ge 0) {
      $bad = $false
      for ($k = 0; $k -lt $code.Length; $k++) { if ([int][char]$code[$k] -gt 127) { $bad = $true; break } }
      if ($bad) {
        Add-Finding 'ASCIITEXT' $rel $ln '字符串字面量含非 ASCII 字符(显示文本须英文)'
        $nonAsciiLiteral++
      }
    }
  }

  # 11) 控制语句/函数的左大括号必须同行(K&R); else 必须写成 } else {
  for ($i = 1; $i -lt $lines.Count; $i++) {
    $cur = $lines[$i].Trim()
    $prev = $lines[$i - 1].Trim()
    if ($cur -eq '{' -and $prev -ne '') {
      if ($prev.StartsWith('//') -or $prev.IndexOf('{') -ge 0) { } elseif ($prev -match '^(if|for|while|switch|else)\b' -or
          ($prev.EndsWith(')') -and -not $prev.EndsWith(';') -and -not $prev.EndsWith('='))) {
        Add-Finding 'K&R' $rel ($i + 1) ('左大括号未与上一行同行: ' + $prev)
        $controlAllman++
      }
    }
    if ($cur -eq 'else' -and ($i + 1) -lt $lines.Count -and $lines[$i + 1].Trim() -eq '{') {
      Add-Finding 'K&R' $rel ($i + 1) 'else 独占一行(应为 } else {)'
      $controlAllman++
    }
  }
}

# 12) CLI 基线命令(AI_RULES 第 17 章第 4 条)
$baseline = @(
  'help', 'tasklist', 'echo-parameters', 'echo-3-parameters', 'system_info', 'query-heap',
  'run-time-stats', 'trace', 'led_ctrl', 'eprom_clear', 'eprom_test', 'dac_set', 'rtc_get',
  'rtc_set', 'bkram_clear', 'rtc_reset', 'watchdog', 'dir', 'cd', 'pwd', 'type', 'copy', 'del',
  'ren', 'mkdir', 'rmdir', 'disk', 'reset_mcu', 'delay_test'
)
$cliSources = @(
  'MCU_Application\sPlcPort\sPlcCli.c',
  'MCU_Application\sPlcPort\sPlcDisk.c',
  'MCU_Application\sPlcPort\sPlcCliPort.c',
  'MCU_Application\lib\cli\cmd_fun.c',
  'MCU_Application\lib\cli\FreeRTOS_CLI.c'
)
$cliText = ''
foreach ($s in $cliSources) {
  $p = Join-Path $repoRoot $s
  if (Test-Path -LiteralPath $p) { $cliText += [System.IO.File]::ReadAllText($p) }
}
$missingCmd = 0
foreach ($name in $baseline) {
  if ($cliText.IndexOf('"' + $name + '"') -lt 0) {
    Add-Finding 'CLI' 'MCU_Application\sPlcPort' 0 ('基线命令缺失: ' + $name)
    $missingCmd++
  }
}

# 13) 软件延时统一(AI_RULES 第 22 章): 只允许 lib/libcpu.c 的 softDelayUs/softDelayMs
$delayFiles = @(
  'MCU_Application\lib\libcpu.c',
  'MCU_Application\lib\libdbg.c',
  'MCU_Application\dcHmi\hmiDriver.c',
  'MCU_Application\dcHmi\hmiUserUart.c'
)
foreach ($f in $files) { $delayFiles += $f.FullName.Substring($repoRoot.Length).TrimStart('\') }
$delaySeen = @{}
foreach ($relPath in $delayFiles) {
  if ($delaySeen.ContainsKey($relPath)) { continue }
  $delaySeen[$relPath] = 1
  $p = Join-Path $repoRoot $relPath
  if (-not (Test-Path -LiteralPath $p)) { continue }
  $lines = [System.IO.File]::ReadAllLines($p)
  for ($i = 0; $i -lt $lines.Count; $i++) {
    $code = Get-CodePart $lines[$i]
    # HAL_Delay 依赖 1ms 系统节拍且必须靠中断推进; 仅 libcpu.c 的 tick 自检把它当被测对象
    if ($code -match 'HAL_Delay\s*\(' -and $relPath -ne 'MCU_Application\lib\libcpu.c') {
      Add-Finding 'DELAY' $relPath ($i + 1) '禁止用 HAL_Delay 做延时(改用 softDelayMs/softDelayUs 或 vTaskDelay)'
    }
    # 空循环忙等延时: for(...); 空体, 或 while(cnt--) 递减空循环; while(1) 死等属故障/停机语义、比较型 while 属外设就绪等待, 均不在此列
    if ($code -match 'for\s*\([^)]*\)\s*;\s*$' -or $code -match 'while\s*\(\s*[A-Za-z_]\w*\s*--\s*\)\s*;\s*$') {
      Add-Finding 'DELAY' $relPath ($i + 1) '禁止用空循环做延时(改用 softDelayMs/softDelayUs)'
    }
  }
}

# 14) 公共区跨板可用(AI_RULES 第 17 章第 2 条): sPlcPort 根目录文件不得出现裸外设句柄名
#     板级句柄一律经 sPlcBoardCap.h 的 CONFIG_BOARD_*_HANDLE 或 presence 宏间接引用,
#     否则"公共区里的东西一定跨板可用"这条规则就无法机械判定
#     例外: sPlcBoardCap.h 本身就是句柄名映射表, 默认值必然写真实句柄名
$bareHandle = '\b(hdac\w*|hadc\d*|huart\d|hspi\d|hi2c\d|htim\d+|hiwdg|hrtc|hcan\d?|hsdio)\b'
$pubDir = Join-Path $repoRoot 'MCU_Application\sPlcPort'
Get-ChildItem -LiteralPath $pubDir -File | Where-Object { $_.Extension -in '.c', '.h' -and $_.Name -ne 'sPlcBoardCap.h' } | ForEach-Object {
  $relPath = $_.FullName.Substring($repoRoot.Length).TrimStart('\')
  $lines = [System.IO.File]::ReadAllLines($_.FullName)
  for ($i = 0; $i -lt $lines.Count; $i++) {
    $code = Get-CodePart $lines[$i]
    if ($code -match $bareHandle) {
      Add-Finding 'PUBLIC' $relPath ($i + 1) ('公共区出现裸外设句柄 ' + $Matches[1] + ': 改用 CONFIG_BOARD_*_HANDLE 或 presence 宏')
    }
  }
}

# 15) HMI 页号与屏幕工程页序一致(AI_RULES 第 9 章): dcHmiRes.h 页面宏数值必须等于
#     dwLaser.tftprj 里该页的序号(从 0 起), 否则 SetScreen 会跳到别的页或越界。
#     2026-12 回归: TIME_INPUT 插入页 6 后弹窗页被写成 36~40(实为 35~39), 五个弹窗整体错位。
$hmiResPath = Join-Path $repoRoot 'MCU_Application\MainApp\dcHmiRes.h'
$prjPath = Join-Path $repoRoot 'vTFT_HMI\dwLaser.tftprj'
if ((Test-Path -LiteralPath $hmiResPath) -and (Test-Path -LiteralPath $prjPath)) {
  $prjText = [System.IO.File]::ReadAllText($prjPath)
  $pageOrder = New-Object System.Collections.Generic.List[string]
  foreach ($m in [regex]::Matches($prjText, '<Page\s+RelativePath="([^"]+)"')) {
    $name = $m.Groups[1].Value -replace '\.tft$', ''
    $pageOrder.Add($name)
  }
  $hdrLines = [System.IO.File]::ReadAllLines($hmiResPath)
  $inPageBlock = $false
  for ($i = 0; $i -lt $hdrLines.Count; $i++) {
    $ln = $hdrLines[$i]
    if (-not $inPageBlock) {
      if ($ln.Contains('HMI页面编号')) { $inPageBlock = $true }
      continue
    }
    if ($ln.Trim().StartsWith('// ***')) { break }
    if ($ln -match '^\s*#define\s+(GDDC_PAGE_\w+)\s+([0-9]+)') {
      $pageMacro = $Matches[1]
      $pageVal = [int]$Matches[2]
      $idx = $pageOrder.IndexOf($pageMacro)
      if ($idx -lt 0) {
        Add-Finding 'PAGEMAP' 'MCU_Application\MainApp\dcHmiRes.h' ($i + 1) ("页宏 {0}={1} 在屏幕工程 dwLaser.tftprj 中无对应页面" -f $pageMacro, $pageVal)
      } elseif ($idx -ne $pageVal) {
        Add-Finding 'PAGEMAP' 'MCU_Application\MainApp\dcHmiRes.h' ($i + 1) ("页号错位 {0}: 宏={1}, 屏幕工程页序={2}" -f $pageMacro, $pageVal, $idx)
      }
    }
  }
}

# 16) 通道存在性位图与功率上限自洽(AI_RULES 13.1 / Doc/G5配置与双固件方案.md):
#     每个 config/<板>/AppConfig.h 必须显式定义 CONFIG_LASER_CH_MASK(公共头兜底只保证编过, 不算声明);
#     bit0/bit2(CH0/CH2 红指示)必须置 1; bit1(CH1=980)必须与同分支内 CONFIG_MAX_LASER_POWER_CH1 > 0 一致。
$cfgRoot = Join-Path $repoRoot 'MCU_Application\config'
if (Test-Path -LiteralPath $cfgRoot) {
  foreach ($cd in (Get-ChildItem -LiteralPath $cfgRoot -Directory)) {
    $appCfg = Join-Path $cd.FullName 'AppConfig.h'
    if (-not (Test-Path -LiteralPath $appCfg)) { continue }
    $relPath = $appCfg.Substring($repoRoot.Length).TrimStart('\')
    $txt = [System.IO.File]::ReadAllText($appCfg)
    $maskDefs = [regex]::Matches($txt, '#define\s+CONFIG_LASER_CH_MASK\s+(0[xX][0-9A-Fa-f]+|\d+)')
    if ($maskDefs.Count -eq 0) {
      Add-Finding 'CHMASK' $relPath 0 '未显式定义 CONFIG_LASER_CH_MASK(板级 AppConfig.h 必须声明通道存在性位图)'
      continue
    }
    foreach ($m in $maskDefs) {
      $raw = $m.Groups[1].Value
      $val = if ($raw -like '0[xX]*') { [Convert]::ToInt32($raw.Substring(2), 16) } else { [int]$raw }
      $lineNo = ($txt.Substring(0, $m.Index) -split "`n").Count
      if (($val -band 0x05) -ne 0x05) {
        Add-Finding 'CHMASK' $relPath $lineNo ('位图 0x{0:X2} 未包含 CH0/CH2(1470 与红指示必须存在)' -f $val)
      }
      $ch1 = [regex]::Match($txt.Substring($m.Index), '#define\s+CONFIG_MAX_LASER_POWER_CH1\s+(\d+)')
      if ($ch1.Success) {
        $v1 = [int]$ch1.Groups[1].Value
        $bit1 = (($val -band 0x02) -ne 0)
        if (($v1 -gt 0) -ne $bit1) {
          Add-Finding 'CHMASK' $relPath $lineNo ('位图 0x{0:X2} 的 CH1 位与 CONFIG_MAX_LASER_POWER_CH1={1} 不一致' -f $val, $v1)
        }
      }
    }
  }
}

# 17) 出厂功率表末点必须覆盖该型号声明上限(AI_RULES 13.1 / Doc/G5配置与双固件方案.md 第 9 章):
#     MainAppLib.c 的 fitLaserToCode 守卫把"表末点(满码功率) < 声明上限"当成"该通道未标定"而整通道封锁,
#     所以出厂表末点低于 CONFIG_MAX_LASER_POWER_CH1 的型号一装机就不出光(0xA2 双路开箱不出光的根因)。
#     本项只查"型号分支内声明"的通道上限(公共区只能声明 CH0 这类全型号共用值, 不在本项范围)。
$devCfgPath = Join-Path $repoRoot 'MCU_Application\sPlcPort\sPlcDeviceCfg.c'
if ((Test-Path -LiteralPath $cfgRoot) -and (Test-Path -LiteralPath $devCfgPath)) {
  # 型号 -> 出厂表 CH1 末点 calibrationPwr1[19](同一型号出现多个分支时取最后一个)
  $tblLast = @{}
  $curModel = $null
  foreach ($ln in [System.IO.File]::ReadAllLines($devCfgPath)) {
    if ($ln -match '^\s*#\s*(?:if|elif)\b.*defined\s*\(\s*(MODLE_\w+)\s*\)') { $curModel = $Matches[1]; continue }
    if ($ln -match '^\s*#\s*endif\b') { $curModel = $null; continue }
    if ($null -ne $curModel -and $ln -match 'calibrationPwr1\s*\[\s*19\s*\]\s*=\s*(\d+)') { $tblLast[$curModel] = [int]$Matches[1] }
  }
  foreach ($cd in (Get-ChildItem -LiteralPath $cfgRoot -Directory)) {
    $appCfg = Join-Path $cd.FullName 'AppConfig.h'
    if (-not (Test-Path -LiteralPath $appCfg)) { continue }
    $relPath = $appCfg.Substring($repoRoot.Length).TrimStart('\')
    $cfgLines = [System.IO.File]::ReadAllLines($appCfg)
    $curModel = $null
    for ($i = 0; $i -lt $cfgLines.Count; $i++) {
      $ln = $cfgLines[$i]
      if ($ln -match '^\s*#\s*(?:if|elif)\b.*defined\s*\(\s*(MODLE_\w+)\s*\)') { $curModel = $Matches[1]; continue }
      if ($ln -match '^\s*#\s*(?:if|elif|ifdef|ifndef)\b') { continue }
      if ($ln -match '^\s*#\s*endif\b') { $curModel = $null; continue }
      if ($null -eq $curModel) { continue }
      $m1 = [regex]::Match($ln, '#define\s+CONFIG_MAX_LASER_POWER_CH1\s+(\d+)')
      if (-not $m1.Success) { continue }
      $v1 = [int]$m1.Groups[1].Value
      if ($v1 -le 0) { continue }
      if (-not $tblLast.ContainsKey($curModel)) {
        Add-Finding 'PWRTLB' $relPath ($i + 1) ('型号 {0} 在 sPlcDeviceCfg.c 无出厂功率表分支(装机无可用表)' -f $curModel)
      } elseif ($tblLast[$curModel] -lt $v1) {
        Add-Finding 'PWRTLB' $relPath ($i + 1) ('型号 {0} 出厂表 CH1 末点 {1}({2:0.0}W) < 声明上限 {3}({4:0.0}W): 装机即整通道封锁, 需改上限或实测标定到上限' -f $curModel, $tblLast[$curModel], ($tblLast[$curModel] / 10.0), $v1, ($v1 / 10.0))
      }
    }
  }
}

# 18) uvprojx 构建输入存在性(第四轮复核附录 B 第 10 项, 2026-12-19 落地):
#     13.1 维护集合内每个 .uvprojx 的 <File>/FilePath 相对其 MDK-ARM 目录必须能解析到真实文件;
#     新出现的失效条目一律判违规机械拦截。已登记的所有者裁决欠账(见 out/uvprojx_broken_refs_20261219.md
#     与工程质量门 6.1)列入下方基线, 基线条目消失(已修复/路径变更)同样判违规, 迫使基线同步更新。
#     维护集合外的历史工程(G5_A0/G5_TRI_A1/M12 等)与 build_logs/out 下的备份不在本项范围。
$uvprojxScope = Get-ChildItem -LiteralPath $repoRoot -Recurse -Filter *.uvprojx | Where-Object {
  $_.FullName -notmatch '\\(out|build_logs)\\' -and
  ($_.FullName -match 'RASPI' -or $_.FullName -match 'G5_TRI_A1_20260915')
}
# 基线键 = 工程相对路径(/) + '|' + 工程内原始 FilePath
# 键与待裁决编号的对应(证据见 out/uvprojx_broken_refs_20261219.md B 节, 各键在工程内出现 2 次):
#   B1 = sPlcAdc.c      B2 = sPlcDac.c        B3 = sPlcI2C_HDC1080.c
#   B4 = sPlcEprom_I2C.c   B5 = sPlcPMU_STM32.c
$uvprojxBaseline = @(
  'MCU_Application/targetBoard_G9_TRI_A1_RASPI/MDK-ARM/targetBoard_G9_TRI_A1_RASPI.uvprojx|..\..\sPlcPort\sPlcAdc.c',                # B1
  'MCU_Application/targetBoard_G9_TRI_A1_RASPI/MDK-ARM/targetBoard_G9_TRI_A1_RASPI.uvprojx|..\..\sPlcPort\sPlcDac.c',                # B2
  'MCU_Application/targetBoard_G9_TRI_A1_RASPI/MDK-ARM/targetBoard_G9_TRI_A1_RASPI.uvprojx|..\..\sPlcPort\sPlcEprom_I2C.c',          # B4
  'MCU_Application/targetBoard_G9_TRI_A1_RASPI/MDK-ARM/targetBoard_G9_TRI_A1_RASPI.uvprojx|..\..\sPlcPort\sPlcI2C_HDC1080.c',        # B3
  'MCU_Application/targetBoard_G9_TRI_A1_RASPI/MDK-ARM/targetBoard_G9_TRI_A1_RASPI.uvprojx|..\..\sPlcPort\sPlcPMU_STM32.c',            # B5
  # C1/C2: 1V0（原 20260106 目录）app 已列入 13.1 暂时停止维护，为暂缓收口的旧 M450 工程，2026-12-25 板级 legacy 文件(eprom.c/chipLaser.c)随 2V0 公共化删除后失效；
  # C3/C4: 同日板级 chipIoIn.c/chipIoOut.c 收口到公共 sPlcIoIn.c/sPlcIoOut.c 后，旧工程这两条引用一并失效；
  # 维持既有欠账基线（停维护目录不改动），状态改变/收口时须从本基线删除（腐烂检测会判违规）。
  'MCU_Application/targetBoard_M450_RASPI_1V0/MDK-ARM/targetBoard_M450_RASPI_20260106.uvprojx|..\..\sPlcPort\M450_RASPI_2V0\eprom.c',   # C1
  'MCU_Application/targetBoard_M450_RASPI_1V0/MDK-ARM/targetBoard_M450_RASPI_20260106.uvprojx|..\..\sPlcPort\M450_RASPI_2V0\chipLaser.c', # C2
  'MCU_Application/targetBoard_M450_RASPI_1V0/MDK-ARM/targetBoard_M450_RASPI_20260106.uvprojx|..\..\sPlcPort\M450_RASPI_2V0\chipIoIn.c',  # C3
  'MCU_Application/targetBoard_M450_RASPI_1V0/MDK-ARM/targetBoard_M450_RASPI_20260106.uvprojx|..\..\sPlcPort\M450_RASPI_2V0\chipIoOut.c'  # C4
)
$uvprojxSeen = @{}
$uvprojxKnown = 0
foreach ($proj in $uvprojxScope) {
  $projRel = $proj.FullName.Substring($repoRoot.Length).TrimStart('\') -replace '\\', '/'
  [xml]$projXml = [IO.File]::ReadAllText($proj.FullName)
  foreach ($fileNode in $projXml.SelectNodes('//File')) {
    $fp = $fileNode.FilePath
    if (-not $fp) { continue }
    $resolved = [IO.Path]::GetFullPath((Join-Path $proj.DirectoryName $fp))
    if (Test-Path -LiteralPath $resolved) { continue }
    $key = $projRel + '|' + $fp
    $uvprojxSeen[$key] = [int]$uvprojxSeen[$key] + 1
    if ($uvprojxBaseline -contains $key) {
      $uvprojxKnown++
    }
    else {
      Add-Finding 'UVPROJX' $projRel 0 ("新增失效工程引用: $fp (文件不存在; 需修复或按所有者裁决登记基线)")
    }
  }
}
foreach ($baseKey in $uvprojxBaseline) {
  if (-not $uvprojxSeen.ContainsKey($baseKey)) {
    Add-Finding 'UVPROJX' ($baseKey.Split('|')[0]) 0 ("机检基线已失效(条目已修复或路径变更): $($baseKey.Split('|')[1]); 请同步更新 uvprojx 基线")
  }
}
if ($uvprojxKnown -gt 0) {
  Write-Host ("audit: UVPROJX 登记在案的所有者裁决欠账 {0} 条(未判违规, 见工程质量门 6.1)" -f $uvprojxKnown)
}

# ------------------- 19) 文档编码(.md 无 BOM + CRLF, AI_RULES 4.5) -------------------
# 白名单口径: 只列现行规则/工作文档; 历史归档、审核报告及其附件、待办类按 4.5 保持原状、不机检。
# 登记原则: ①被 AI_RULES 25.1 点名为核心文档的一律在内; ②长期维护的台账/部署文档在内;
#           ③一次性报告、会诊原文、复核记录、待办不在内(它们不进制度, 只做追溯)。
$docRuleFiles = @(
  'AI_RULES.md',
  'AGENTS.md',
  'AI速查卡.md',
  'MCU_Application/AGENTS.md',
  'MCU_Application/Doc/工程质量门检查清单.md',
  'MCU_Application/Doc/病历列表页UI规格.md',
  'MCU_Application/Doc/病历规格变更日志归档.md',
  'MCU_Application/Doc/软件缺陷列表.md'
)
# 4.5 唯一例外: 缺陷台账带 BOM(其余白名单文档无 BOM)
$docBomRequired = @(
  'MCU_Application/Doc/软件缺陷列表.md'
)
$docScanned = 0
foreach ($docRel in $docRuleFiles) {
  $docFull = Join-Path $repoRoot ($docRel -replace '/', '\')
  if (-not (Test-Path -LiteralPath $docFull)) {
    Add-Finding 'DOCENC' $docRel 0 '白名单内现行文档不存在(改名/移动后须同步 docRuleFiles)'
    continue
  }
  $docScanned++
  $docBytes = [System.IO.File]::ReadAllBytes($docFull)
  $docHasBom = ($docBytes.Length -ge 3 -and $docBytes[0] -eq 0xEF -and $docBytes[1] -eq 0xBB -and $docBytes[2] -eq 0xBF)
  if ($docBomRequired -contains $docRel) {
    if (-not $docHasBom) {
      Add-Finding 'DOCENC' $docRel 0 '缺陷台账按 4.5 例外须带 UTF-8 BOM(当前无 BOM)'
    }
  }
  elseif ($docHasBom) {
    Add-Finding 'DOCENC' $docRel 0 '现行文档带 UTF-8 BOM(4.5 要求无 BOM; 例外见 docBomRequired)'
  }
  try { $docText = $utf8Strict.GetString($docBytes) }
  catch {
    Add-Finding 'DOCENC' $docRel 0 '不是合法 UTF-8(可能是 GBK/ANSI)'
    continue
  }
  if ($docText.Length -gt 0 -and $docText[0] -eq [char]0xFEFF) { $docText = $docText.Substring(1) }
  $docLf = ([regex]::Matches($docText, "`n")).Count
  $docCrlf = ([regex]::Matches($docText, "`r`n")).Count
  if ($docLf -eq 0) {
    Add-Finding 'DOCENC' $docRel 0 '无换行符(空文件或单行未换行)'
  }
  elseif ($docLf -ne $docCrlf) {
    Add-Finding 'DOCENC' $docRel 0 ("换行不是纯 CRLF(LF {0} 处, 其中 CRLF {1} 处; 4.5 要求 CRLF)" -f $docLf, $docCrlf)
  }
}

# ---------------------------- 输出 ----------------------------
$checkNames = [ordered]@{
  'BOM'          = '编码 BOM'
  'ENC'          = 'UTF-8 合法性'
  'EOF'          = '文件尾换行'
  'HEADER'       = '文件头编码约定'
  'INVISIBLE'    = '不可见字符'
  'TAB'          = '行首 Tab'
  'TRAILWS'      = '行尾空白'
  'BLOCKCOMMENT' = '块注释'
  'TODO'         = '未完成标记'
  'ASCIITEXT'    = '显示文本 ASCII'
  'K&R'          = '大括号 K&R'
  'CLI'          = 'CLI 基线命令'
  'DELAY'        = '软件延时统一'
  'PUBLIC'       = '公共区跨板可用'
  'PAGEMAP'      = 'HMI页号与屏幕工程一致'
  'CHMASK'       = '通道位图与功率上限自洽'
  'PWRTLB'       = '出厂功率表末点覆盖声明上限'
  'UVPROJX'      = 'uvprojx 引用存在性'
  'DOCENC'       = '文档编码(.md 无 BOM + CRLF; 台账例外带 BOM)'
}

Write-Host ("audit: 扫描自编源文件 {0} 个 (MainApp / sPlc / sPlcPort / config 板级)" -f $files.Count)
Write-Host ("audit: 扫描现行文档 {0} 个 (.md; 归档/报告类按 4.5 不机检)" -f $docScanned)
foreach ($key in $checkNames.Keys) {
  $n = 0
  foreach ($x in $findings) { if ($x.Check -eq $key) { $n++ } }
  if ($n -eq 0) {
    if ($ShowPass) { Write-Host ("  [PASS] {0}" -f $checkNames[$key]) }
  } else {
    Write-Host ("  [FAIL] {0}: {1} 处" -f $checkNames[$key], $n)
    $shown = 0
    foreach ($x in $findings) {
      if ($x.Check -ne $key) { continue }
      if ($shown -ge 20) { Write-Host '         ... 其余略(见 -Json 全量输出)'; break }
      if ($x.Line -gt 0) { Write-Host ("         {0}:{1}: {2}" -f $x.Path, $x.Line, $x.Message) }
      else { Write-Host ("         {0}: {1}" -f $x.Path, $x.Message) }
      $shown++
    }
  }
}

if ($Json) {
  $jsonPath = $Json
  if (-not [System.IO.Path]::IsPathRooted($jsonPath)) { $jsonPath = Join-Path $repoRoot $jsonPath }
  $findings | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $jsonPath -Encoding UTF8
  Write-Host ("audit: 明细已写入 {0}" -f $jsonPath)
}

if ($findings.Count -eq 0) {
  Write-Host ("audit: 全部通过 (可机检项 {0} 项, 0 违规)" -f $checkNames.Count)
  exit 0
}

Write-Host ("audit: 共 {0} 处违规, 门禁不通过" -f $findings.Count)
exit 1
