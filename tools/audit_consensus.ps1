# ----------------------------------------------------------------------------
# audit_consensus.ps1 - 三方模型专家会诊编排(豆包 + Qwen4-35B-A3B + Qwen3.8-Flash-Next)
# 用途: AI_RULES 0.9(至高规则)与第 25 章的执行入口——规则文件完整审计、按规则的全面代码审计,
#       必须由三方各自独立出 verdict, 逐条(含改进建议)一致才成立; 不一致的条目进入复合轮次,
#       3 轮仍不一致登记"会诊未决"交所有者裁决, 不得以多数票收口
# 用法:
#   tools\audit_consensus.ps1 -Probe
#   tools\audit_consensus.ps1 -Scope Rules -Material out\material.md -DoubaoVerdict out\doubao_r1.json
#   tools\audit_consensus.ps1 -Scope Code -Material a.md,b.md -DoubaoVerdict out\doubao_r2.json -Round 2 -Previous out\audit_consensus\round1_qwen38.json,out\audit_consensus\round1_qwen4.json,out\doubao_r1.json
#   tools\audit_consensus.ps1 -Compare -Verdict out\doubao_r1.json,out\audit_consensus\round1_qwen38.json,out\audit_consensus\round1_qwen4.json
# 说明:
#   - 两路本地模型由 tools\ai_review.ps1 执行(-Profile qwen38 / qwen4), 一律经公网 IP 连接
#     (47.122.104.97:8080 / :8081, 2026-12-17 定案), 本脚本只做材料分发、取回与三方比对
#   - 豆包一方(本方)的结论必须由本会话主模型亲自出具并写成同一格式 JSON, 不由任何本地模型代填
#   - 25.5 机检: 顶层/条目字段固定(缺字段、自造字段退回), verdict 限 PASS/FAIL/WARN/NA 四值,
#     evidence 不得为空; 25.6③ 建议按"坐标+动作"归一签名比对, 措辞不同但指向同一 id/动作视为一致
#   - 材料三方同一份、同一轮次; 轮次>1 时自动附加三方上一轮原文, 只重审未一致条目
#   - 密钥严禁入库: -ApiKey -> 环境变量 STRATA_AI_KEY -> %LOCALAPPDATA%\dwLaser\strata_ai_key.txt
#   - 输出目录(默认 out\, 不入库)存 prompt、三方原始意见与 consensus_roundN.md
#   - 退出码: 0=三方逐条一致 1=存在不一致/未决或调用失败 2=参数/环境错误
# ----------------------------------------------------------------------------
param(
  [ValidateSet('Rules', 'Code')]
  [string]$Scope = 'Rules',
  [string[]]$Material,
  [string]$DoubaoVerdict,
  [string[]]$Verdict,
  [string[]]$Previous,
  [string]$OutDir = 'out\audit_consensus',
  [int]$Round = 1,
  [int]$MaxTokens = 8192,
  [double]$Temperature = 0.3,
  [int]$TimeoutSec = 900,
  [string]$ApiKey,
  [switch]$Probe,
  [switch]$Compare,
  [switch]$KeepReasoning,
  [switch]$AllowLan
)

$ErrorActionPreference = 'Stop'

# 版本守卫: 本脚本含中文且按 PowerShell 7 编写; 5.1 对无 BOM 的 UTF-8 会按 GBK 误读而解析失败
if ($PSVersionTable.PSVersion.Major -lt 7) {
  Write-Host 'audit_consensus: 本脚本需要 PowerShell 7 运行，请改用 pwsh（pwsh tools\audit_consensus.ps1）。' -ForegroundColor Yellow
  Write-Host 'audit_consensus: PowerShell 7 or newer is required; run this script with pwsh.'
  exit 2
}

$repoRoot = Split-Path -Parent $PSScriptRoot
$aiReview = Join-Path $PSScriptRoot 'ai_review.ps1'
if (-not [IO.File]::Exists($aiReview)) { Write-Host "audit_consensus: 缺少 $aiReview" -ForegroundColor Red; exit 2 }

# 兼容 `pwsh -File` 传参: 从 cmd/任务计划调用时 "a,b,c" 会整体变成一个字符串, 这里按逗号再拆一次
function Split-List {
  param([string[]]$Items)
  $out = @()
  foreach ($i in $Items) {
    foreach ($p in ($i -split ',')) { if ($p.Trim().Length -gt 0) { $out += $p.Trim() } }
  }
  return $out
}
if ($Material) { $Material = Split-List $Material }
if ($Verdict) { $Verdict = Split-List $Verdict }
if ($Previous) { $Previous = Split-List $Previous }

function Resolve-FullPath {
  param([string]$Path)
  if ([IO.Path]::IsPathRooted($Path)) { return $Path }
  return [IO.Path]::GetFullPath((Join-Path $repoRoot $Path))
}

function Read-TextFile {
  param([string]$Path)
  return [IO.File]::ReadAllText($Path, [Text.UTF8Encoding]::new($false))
}

function Write-TextFile {
  param([string]$Path, [string]$Text)
  $dir = Split-Path -Parent $Path
  if ($dir -and -not [IO.Directory]::Exists($dir)) { [IO.Directory]::CreateDirectory($dir) | Out-Null }
  [IO.File]::WriteAllText($Path, ($Text -replace "`r`n", "`n"), [Text.UTF8Encoding]::new($false))
}

# ---------------- 探测 ----------------
if ($Probe) {
  $pArgs = @{ Probe = $true }
  if ($ApiKey) { $pArgs['ApiKey'] = $ApiKey }
  if ($AllowLan) { $pArgs['AllowLan'] = $true }
  & $aiReview @pArgs
  exit $LASTEXITCODE
}

# 从本地模型答复里取出 verdict JSON: 先认 ```json 代码块, 再退回到"从右往左找可解析的平衡花括号块",
# 因为本地模型常写成 ```JSON/无语言标记/纯 JSON 文本, 只认一种写法会把合规结论判成格式不合规
function Extract-VerdictJson {
  param([string]$Raw)
  $blocks = [regex]::Matches($Raw, '(?s)```[a-zA-Z]*\s*(\{.*?)```')
  foreach ($b in $blocks) {
    $cand = $b.Groups[1].Value
    if ($cand -match '"items"') {
      try { $null = $cand | ConvertFrom-Json -Depth 64; return $cand.Trim() } catch { }
    }
  }
  $starts = @()
  for ($i = 0; $i -lt $Raw.Length; $i++) { if ($Raw[$i] -eq '{') { $starts += $i } }
  for ($k = $starts.Count - 1; $k -ge 0; $k--) {
    $s = $starts[$k]
    $depth = 0; $inStr = $false; $esc = $false; $endIdx = -1
    for ($j = $s; $j -lt $Raw.Length; $j++) {
      $ch = $Raw[$j]
      if ($inStr) {
        if ($esc) { $esc = $false }
        elseif ($ch -eq '\') { $esc = $true }
        elseif ($ch -eq '"') { $inStr = $false }
        continue
      }
      if ($ch -eq '"') { $inStr = $true; continue }
      if ($ch -eq '{') { $depth++ }
      elseif ($ch -eq '}') { $depth--; if ($depth -eq 0) { $endIdx = $j; break } }
    }
    if ($endIdx -gt $s) {
      $cand = $Raw.Substring($s, $endIdx - $s + 1)
      if ($cand -match '"items"') {
        try { $null = $cand | ConvertFrom-Json -Depth 64; return $cand } catch { }
      }
    }
  }
  return $null
}

# ---------------- verdict JSON 读取 ----------------
function Get-VerdictTag {
  param([string]$ModelId, [string]$Path)
  $m = ''
  if ($ModelId) { $m = $ModelId.ToLower() }
  if ($m -match 'doubao|豆包') { return '豆包' }
  if ($m -match 'qwen3\.8|qwen38') { return 'Qwen3.8' }
  if ($m -match 'qwen4') { return 'Qwen4' }
  # 模型自报 ID 不可靠(本地模型可能填 qwen-auditor 之类), 退一步按文件名识别
  $leaf = ''
  if ($Path) { $leaf = [IO.Path]::GetFileNameWithoutExtension($Path).ToLower() }
  if ($leaf -match 'doubao|豆包') { return '豆包' }
  if ($leaf -match 'qwen38|qwen3\.8|qwen3_8') { return 'Qwen3.8' }
  if ($leaf -match 'qwen4') { return 'Qwen4' }
  return $ModelId
}

# 25.5 字段固定: 缺字段或自造字段一律按"格式不合规"退回该方重出
$script:allowedTopFields = @('model', 'scope', 'round', 'items')
$script:allowedItemFields = @('id', 'verdict', 'evidence', 'suggestion')
$script:verdictEnum = @('PASS', 'FAIL', 'WARN', 'NA')

function Test-VerdictKeys {
  param($Obj, [string[]]$Allowed, [string]$Ctx, [string]$Path)
  $keys = @($Obj.PSObject.Properties.Name)
  $missing = @($Allowed | Where-Object { $keys -notcontains $_ })
  $extra = @($keys | Where-Object { $Allowed -notcontains $_ })
  if ($missing.Count -eq 0 -and $extra.Count -eq 0) { return }
  $parts = @()
  if ($missing.Count -gt 0) { $parts += ('缺字段: ' + ($missing -join ', ')) }
  if ($extra.Count -gt 0) { $parts += ('自造字段: ' + ($extra -join ', ')) }
  Write-Host ("audit_consensus: {0} 的{1} {2}，按 25.5 格式不合规退回重出。" -f $Path, $Ctx, ($parts -join '；')) -ForegroundColor Red
  exit 2
}

# 25.6③ 建议指向: 从建议文本提取坐标(条款 id/文件:行/反引号符号/章节引用)与动作类型,
# 归一为签名; 措辞不同但指向同一 id、同一动作 -> 一致, 指向不同 -> 不一致
function Get-SuggestionTarget {
  param([string]$Text)
  if ([string]::IsNullOrWhiteSpace($Text)) {
    return [pscustomobject]@{ Coords = @(); Actions = @(); Sig = '##' }
  }
  $coordPatterns = @(
    '[RSC]-[0-9A-Za-z_./\\:]+',         # R-25.6 / C-sPlcPort/sPlcEprom.c:108 / S-...（含冒号行号）
    '`[^`]+`',                            # 反引号包裹的符号/文件名
    '[\w./\\-]+\.(?:c|h|ps1|py|md)(?::\d+)?',  # 文件路径(可带行号)
    '第\s*[0-9]+\s*章(?:\s*第\s*[0-9]+\s*条)?'  # 第 N 章第 M 条
  )
  $rawCoords = New-Object System.Collections.Generic.List[string]
  foreach ($p in $coordPatterns) {
    foreach ($m in [regex]::Matches($Text, $p)) {
      $val = $m.Value.Trim().Replace('\', '/')
      if (-not $rawCoords.Contains($val)) { $rawCoords.Add($val) }
    }
  }
  # 归一: 条款 id(R-)/章节引用保留原文小写; 文件类坐标统一为"文件名(:行号)"，
  # 使 C-前缀/全路径/裸文件名三种写法指向同一坐标
  $coords = New-Object System.Collections.Generic.List[string]
  foreach ($rc in $rawCoords) {
    $v = $rc.Trim('`')
    if ($v -match '^R-' -or $v -match '^第') {
      $canon = $v.ToLowerInvariant()
    } else {
      $v = $v -replace '^[CS]-', ''
      $fm = [regex]::Match($v, '([^/]+?\.(?:c|h|ps1|py|md))(?::(\d+))?', 'IgnoreCase')
      if ($fm.Success) {
        $canon = $fm.Groups[1].Value.ToLowerInvariant()
        if ($fm.Groups[2].Success) { $canon += (':' + $fm.Groups[2].Value) }
      } else { $canon = $v.ToLowerInvariant() }
    }
    if (-not $coords.Contains($canon)) { $coords.Add($canon) }
  }
  $coords.Sort()
  $actionLex = [ordered]@{
    '守卫' = '守卫|guard|#if'
    '删除' = '删除|删掉|移除|去掉|去除|delete|remove'
    '新增' = '新增|添加|补[齐充录]?|增加|add'
    '修改' = '修改|改[为写成进]|修订|调整|重写|重命名|rename|change|modify|update'
    '校验' = '校验|验证|检查|validate|check'
  }
  $actions = New-Object System.Collections.Generic.List[string]
  foreach ($k in $actionLex.Keys) {
    if ([regex]::IsMatch($Text, $actionLex[$k], 'IgnoreCase')) { $actions.Add($k) }
  }
  # 守卫是具体动作时，"加 guard/去掉引用"之类的新增删除措辞属附带表述，归并到守卫，避免误判
  if ($actions.Contains('守卫')) {
    foreach ($generic in @('新增', '删除', '修改')) { $actions.Remove($generic) | Out-Null }
  }
  $actions.Sort()
  return [pscustomobject]@{
    Coords  = @($coords)
    Actions = @($actions)
    Sig     = (($coords -join '|') + '##' + ($actions -join '|'))
  }
}

function Import-Verdict {
  param([string]$Path, [string]$ExpectTag)
  if (-not [IO.File]::Exists($Path)) { Write-Host "audit_consensus: 找不到 verdict 文件 $Path" -ForegroundColor Red; exit 2 }
  try {
    $obj = (Read-TextFile $Path) | ConvertFrom-Json -Depth 64
  } catch {
    Write-Host "audit_consensus: $Path 不是合法 JSON：$($_.Exception.Message)" -ForegroundColor Red
    exit 2
  }
  # 25.5 顶层字段固定: model/scope/round/items, 缺字段或自造字段一律格式不合规
  Test-VerdictKeys $obj $script:allowedTopFields '顶层' $Path
  if (-not $obj.items) { Write-Host "audit_consensus: $Path 缺少 items 数组" -ForegroundColor Red; exit 2 }
  $tag = $ExpectTag
  if (-not $tag) { $tag = Get-VerdictTag -ModelId $obj.model -Path $Path }
  $map = @{}
  foreach ($it in $obj.items) {
    # 25.5 条目字段固定: id/verdict/evidence/suggestion
    Test-VerdictKeys $it $script:allowedItemFields 'items 条目' $Path
    if (-not $it.id) {
      Write-Host "audit_consensus: $Path 存在无 id 的条目，按 25.5 格式不合规退回重出。" -ForegroundColor Red; exit 2
    }
    $v = ([string]$it.verdict).Trim().ToUpper()
    if ($script:verdictEnum -notcontains $v) {
      Write-Host ("audit_consensus: {0} 条目 {1} 的 verdict='{2}' 不在四值枚举 PASS/FAIL/WARN/NA，按 25.5 退回重出。" -f $Path, $it.id, $it.verdict) -ForegroundColor Red
      exit 2
    }
    if ([string]::IsNullOrWhiteSpace([string]$it.evidence)) {
      Write-Host ("audit_consensus: {0} 条目 {1} 的 evidence 为空（25.5/硬性要求：evidence 必须可复核），按格式不合规退回重出。" -f $Path, $it.id) -ForegroundColor Red
      exit 2
    }
    $sug = ''
    if ($it.suggestion) { $sug = ([string]$it.suggestion).Trim() }
    $map[[string]$it.id] = [pscustomobject]@{
      Id        = [string]$it.id
      Verdict   = $v
      Evidence  = [string]$it.evidence
      Suggestion = $sug
      HasSug    = ($sug.Length -gt 0)
    }
  }
  return [pscustomobject]@{
    Path  = $Path
    Model = $obj.model
    Tag   = $tag
    Round = $obj.round
    Items = $map
  }
}

# ---------------- 三方比对(0.9 第 3-4 条 / 25.6) ----------------
function Compare-Trio {
  param($Trio, [int]$RoundNo, [string]$ScopeName)

  $cols = @('豆包', 'Qwen3.8', 'Qwen4')
  $byTag = @{}
  foreach ($v in $Trio) {
    if ($cols -notcontains $v.Tag) {
      Write-Host ("audit_consensus: 无法识别判定方 model='{0}'（文件 {1}）。三方必须是 豆包 / Qwen3.8 / Qwen4。" -f $v.Model, $v.Path) -ForegroundColor Red
      exit 2
    }
    if ($byTag.ContainsKey($v.Tag)) {
      Write-Host ("audit_consensus: 判定方 {0} 出现两份结论（{1} 与 {2}）。同一模型不得充当两方。" -f $v.Tag, $byTag[$v.Tag].Path, $v.Path) -ForegroundColor Red
      exit 2
    }
    $byTag[$v.Tag] = $v
  }
  foreach ($c in $cols) {
    if (-not $byTag.ContainsKey($c)) { Write-Host ("audit_consensus: 缺少 {0} 的结论，三方会诊不成立（按 25.11 受阻）。" -f $c) -ForegroundColor Red; exit 1 }
  }

  $ids = New-Object System.Collections.Generic.List[string]
  foreach ($v in $Trio) { foreach ($k in $v.Items.Keys) { if (-not $ids.Contains($k)) { $ids.Add($k) } } }
  $ids.Sort([StringComparer]::Ordinal)

  $sb = [Text.StringBuilder]::new()
  [void]$sb.AppendLine(('# 三方模型会诊结论（{0}，第 {1} 轮）' -f $ScopeName, $RoundNo))
  [void]$sb.AppendLine('')
  [void]$sb.AppendLine(('- 生成时间: {0}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')))
  [void]$sb.AppendLine(('- 规则依据: AI_RULES 0.9（至高规则）+ 第 25 章；一致判定口径见 25.6'))
  foreach ($c in $cols) {
    $v = $byTag[$c]
    [void]$sb.AppendLine(('- {0}: model={1} | 条目 {2} | 文件 {3}' -f $c, $v.Model, $v.Items.Count, $v.Path))
  }
  [void]$sb.AppendLine('')
  [void]$sb.AppendLine('## 逐条一致矩阵')
  [void]$sb.AppendLine('')
  [void]$sb.AppendLine('| 条目 | 豆包 | Qwen3.8 | Qwen4 | 改进建议 | 判定 |')
  [void]$sb.AppendLine('|---|---|---|---|---|---|')

  $agree = New-Object System.Collections.Generic.List[string]
  $disagree = New-Object System.Collections.Generic.List[string]
  $missing = New-Object System.Collections.Generic.List[string]

  foreach ($id in $ids) {
    $row = @()
    $absent = @()
    foreach ($c in $cols) {
      $v = $byTag[$c]
      if ($v.Items.ContainsKey($id)) { $row += $v.Items[$id].Verdict } else { $row += '—'; $absent += $c }
    }
    $sugFlags = @()
    $sugTargets = @{}
    foreach ($c in $cols) {
      $v = $byTag[$c]
      if ($v.Items.ContainsKey($id) -and $v.Items[$id].HasSug) {
        $sugFlags += $c
        $sugTargets[$c] = Get-SuggestionTarget $v.Items[$id].Suggestion
      }
    }
    $sugText = '无'
    if ($sugFlags.Count -gt 0) { $sugText = ($sugFlags -join '/') + ' 有建议' }
    $verdict = '不一致'
    if ($absent.Count -eq 0) {
      $same = ($row[0] -eq $row[1]) -and ($row[1] -eq $row[2])
      # 25.6③ 建议比对: 全无建议 -> 一致; 三方均有建议 -> 指向(坐标+动作)签名全同才一致;
      # 一方有两方无 -> 不一致(建议有无); 指向不同 -> 不一致(建议指向)
      $sugSame = $false
      $sugReason = ''
      if ($sugFlags.Count -eq 0) {
        $sugSame = $true
      } elseif ($sugFlags.Count -eq 3) {
        $sigs = @($sugTargets[$cols[0]].Sig, $sugTargets[$cols[1]].Sig, $sugTargets[$cols[2]].Sig)
        if (($sigs[0] -eq $sigs[1]) -and ($sigs[1] -eq $sigs[2])) {
          $sugSame = $true
          if ($sugTargets[$cols[0]].Coords.Count -gt 0) { $sugText += '（指向同，措辞略异视为一致）' }
        } else {
          $sugReason = '建议指向'
        }
      } else {
        $sugReason = '建议有无'
      }
      if ($same -and $sugSame) {
        $verdict = '一致'
        $agree.Add($id) | Out-Null
      } else {
        if ($same -and -not $sugSame) { $verdict = '不一致(' + $sugReason + ')' }
        $disagree.Add($id) | Out-Null
      }
    } else {
      $verdict = '不一致(漏条:' + ($absent -join ',') + ')'
      $missing.Add($id) | Out-Null
      $disagree.Add($id) | Out-Null
    }
    [void]$sb.AppendLine(('| {0} | {1} | {2} | {3} | {4} | {5} |' -f $id, $row[0], $row[1], $row[2], $sugText, $verdict))
  }

  [void]$sb.AppendLine('')
  [void]$sb.AppendLine('## 不一致条目明细（复合依据）')
  [void]$sb.AppendLine('')
  if ($disagree.Count -eq 0) {
    [void]$sb.AppendLine('- 无。三方逐条一致，含改进建议口径一致。')
  } else {
    foreach ($id in $disagree) {
      [void]$sb.AppendLine(('### {0}' -f $id))
      foreach ($c in $cols) {
        $v = $byTag[$c]
        if ($v.Items.ContainsKey($id)) {
          $it = $v.Items[$id]
          if ($it.HasSug) {
            $sig = (Get-SuggestionTarget $it.Suggestion).Sig
            [void]$sb.AppendLine(('- {0}: verdict={1} | evidence={2} | suggestion={3} | 建议指向签名={4}' -f $c, $it.Verdict, $it.Evidence, $it.Suggestion, $sig))
          } else {
            [void]$sb.AppendLine(('- {0}: verdict={1} | evidence={2} | suggestion=（无）' -f $c, $it.Verdict, $it.Evidence))
          }
        } else {
          [void]$sb.AppendLine(('- {0}: 未给出该条结论（漏条）' -f $c))
        }
      }
      [void]$sb.AppendLine('')
    }
  }

  [void]$sb.AppendLine('## 结论')
  [void]$sb.AppendLine('')
  if ($disagree.Count -eq 0) {
    [void]$sb.AppendLine(('- **三方一致（{0} 条全部成立）**：本次会诊结论成立，可按 25.4 并入审计报告。' -f $agree.Count))
  } elseif ($RoundNo -ge 3) {
    [void]$sb.AppendLine(('- **会诊未决（第 3 轮仍有 {0} 条不一致）**：按 0.9 第 4 条与 25.6 登记「会诊未决」交所有者按 0.3 裁决，不得以多数票或单方结论收口。' -f $disagree.Count))
  } else {
    [void]$sb.AppendLine(('- **不一致（{0} 条待复合）**：按 0.9 第 4 条只针对这些条目进入第 {1} 轮，三方原文与证据同轮回贴。' -f $disagree.Count, ($RoundNo + 1)))
  }
  [void]$sb.AppendLine(('- 一致 {0} 条 / 不一致 {1} 条 / 其中漏条 {2} 条' -f $agree.Count, $disagree.Count, $missing.Count))

  return [pscustomobject]@{
    Ok       = ($disagree.Count -eq 0)
    Markdown = $sb.ToString()
    Agree    = $agree.Count
    Disagree = $disagree.Count
  }
}

# ---------------- -Compare: 只比对已有三方 JSON ----------------
if ($Compare) {
  if (-not $Verdict -or $Verdict.Count -lt 3) { Write-Host 'audit_consensus: -Compare 需要 -Verdict 三方 JSON（豆包 + Qwen3.8 + Qwen4）。' -ForegroundColor Red; exit 2 }
  $trio = @()
  foreach ($p in $Verdict) { $trio += (Import-Verdict -Path (Resolve-FullPath $p)) }
  $res = Compare-Trio -Trio $trio -RoundNo $Round -ScopeName $Scope
  $outAbs = Resolve-FullPath $OutDir
  $reportPath = Join-Path $outAbs ("consensus_round{0}.md" -f $Round)
  Write-TextFile -Path $reportPath -Text $res.Markdown
  Write-Host ("audit_consensus: 一致 {0} 条 / 不一致 {1} 条 | 报告 {2}" -f $res.Agree, $res.Disagree, $reportPath) -ForegroundColor $(if ($res.Ok) { 'Green' } else { 'Yellow' })
  if ($res.Ok) { exit 0 } else { exit 1 }
}

# ---------------- 默认流程: 分发材料 -> 两路本地模型 -> 三方比对 ----------------
if (-not $Material -or $Material.Count -eq 0) {
  Write-Host 'audit_consensus: 需要 -Material（送审材料文件，可多个）。材料必须含审计范围、逐条证据与结论汇总表（25.4）。' -ForegroundColor Red
  exit 2
}
if (-not $DoubaoVerdict) {
  Write-Host 'audit_consensus: 需要 -DoubaoVerdict（本方豆包 verdict JSON）。豆包这一方必须由本会话主模型亲自出具，不得由本地模型代填。' -ForegroundColor Red
  exit 2
}

$outAbs = Resolve-FullPath $OutDir
if (-not [IO.Directory]::Exists($outAbs)) { [IO.Directory]::CreateDirectory($outAbs) | Out-Null }
$doubaoPath = Resolve-FullPath $DoubaoVerdict
if (-not [IO.File]::Exists($doubaoPath)) { Write-Host "audit_consensus: 找不到 $doubaoPath" -ForegroundColor Red; exit 2 }

# 证据包（三方同一份）
$materialText = [Text.StringBuilder]::new()
foreach ($m in $Material) {
  $mp = Resolve-FullPath $m
  if (-not [IO.File]::Exists($mp)) { Write-Host "audit_consensus: 找不到材料文件 $mp" -ForegroundColor Red; exit 2 }
  [void]$materialText.AppendLine(('### 材料: {0}' -f $m))
  [void]$materialText.AppendLine('')
  [void]$materialText.AppendLine((Read-TextFile $mp).TrimEnd())
  [void]$materialText.AppendLine('')
}

$prompt = [Text.StringBuilder]::new()
[void]$prompt.AppendLine('你是 dwLaser_Application 仓库三方会诊的独立审计员之一。本次只产出你自己的结论，不参考其他两方。')
[void]$prompt.AppendLine('')
[void]$prompt.AppendLine('## 规则依据')
[void]$prompt.AppendLine('按仓库 `AI_RULES.md`（含 0.9 至高规则、第 25 章会诊口径）与材料中引用的规格判定。')
[void]$prompt.AppendLine('')
[void]$prompt.AppendLine('## 硬性要求')
[void]$prompt.AppendLine('1. 只依据材料判定，不得推测、不得补造证据；材料不足以判定时 verdict 用 NA，并在 evidence 写明缺什么。')
[void]$prompt.AppendLine('2. 逐条输出；id 用稳定坐标：规则条款 `R-<章>.<条>`（如 R-0.9、R-25.6），代码问题 `C-<相对路径>:<行号>`，规格条目 `S-<文件名>-<节号>`。材料若给出「条目清单」，必须对该清单逐条覆盖、id 逐字一致，不得增删或改写 id（漏条与多条都判不一致）。')
[void]$prompt.AppendLine('3. 每条给 verdict（PASS / FAIL / WARN / NA）、evidence（材料内坐标或行号，不得为空）、suggestion（改进建议，无建议写空字符串）。')
[void]$prompt.AppendLine('4. 输出必须是一个 ```json 代码块，字段固定，不得增删字段、不得写多余说明：')
[void]$prompt.AppendLine('```json')
[void]$prompt.AppendLine('{"model":"<你的模型 ID>","scope":"' + $Scope.ToLower() + '","round":' + $Round + ',"items":[{"id":"R-0.9","verdict":"PASS","evidence":"第 x 行","suggestion":""}]}')
[void]$prompt.AppendLine('```')
[void]$prompt.AppendLine('5. evidence 必须可复核，禁止"整体符合""基本满足"这类无坐标结论；同一 id 只出现一次。')
[void]$prompt.AppendLine('')
[void]$prompt.AppendLine(('## 本轮信息: scope={0}，round={1}' -f $Scope, $Round))
[void]$prompt.AppendLine('')

if ($Round -gt 1 -and $Previous) {
  [void]$prompt.AppendLine('## 上一轮三方意见（只重审仍未一致的条目，其余条目沿用上一轮结论并在 JSON 中保持原 verdict）')
  [void]$prompt.AppendLine('')
  foreach ($p in $Previous) {
    $pp = Resolve-FullPath $p
    if ([IO.File]::Exists($pp)) {
      [void]$prompt.AppendLine(('### 上一轮原文: {0}' -f $p))
      [void]$prompt.AppendLine('')
      [void]$prompt.AppendLine((Read-TextFile $pp).TrimEnd())
      [void]$prompt.AppendLine('')
    }
  }
}

[void]$prompt.AppendLine('## 待审材料（三方同一份）')
[void]$prompt.AppendLine('')
[void]$prompt.AppendLine($materialText.ToString())

$promptPath = Join-Path $outAbs ("round{0}_prompt.md" -f $Round)
Write-TextFile -Path $promptPath -Text $prompt.ToString()

$trio = @()
$trio += (Import-Verdict -Path $doubaoPath -ExpectTag '豆包')
foreach ($name in @('qwen38', 'qwen4')) {
  $outMd = Join-Path $outAbs ("round{0}_{1}.md" -f $Round, $name)
  $aArgs = @{
    Profile     = $name
    PromptFile  = $promptPath
    OutFile     = $outMd
    MaxTokens   = $MaxTokens
    Temperature = $Temperature
    TimeoutSec  = $TimeoutSec
  }
  if ($ApiKey) { $aArgs['ApiKey'] = $ApiKey }
  if ($KeepReasoning) { $aArgs['KeepReasoning'] = $true }
  if ($AllowLan) { $aArgs['AllowLan'] = $true }
  & $aiReview @aArgs
  if ($LASTEXITCODE -ne 0) {
    Write-Host ("audit_consensus: {0} 调用失败，三方会诊不成立（按 25.11 记受阻）。" -f $name) -ForegroundColor Red
    exit 1
  }
  $raw = Read-TextFile $outMd
  $jsonText = Extract-VerdictJson -Raw $raw
  if (-not $jsonText) {
    Write-Host ("audit_consensus: {0} 未按 25.5 输出 verdict JSON（原文 {1}），按格式不合规退回重出。" -f $name, $outMd) -ForegroundColor Red
    exit 1
  }
  $jsonPath = Join-Path $outAbs ("round{0}_{1}.json" -f $Round, $name)
  Write-TextFile -Path $jsonPath -Text $jsonText
  $expect = 'Qwen4'
  if ($name -eq 'qwen38') { $expect = 'Qwen3.8' }
  $trio += (Import-Verdict -Path $jsonPath -ExpectTag $expect)
}

$res = Compare-Trio -Trio $trio -RoundNo $Round -ScopeName $Scope
$reportPath = Join-Path $outAbs ("consensus_round{0}.md" -f $Round)
Write-TextFile -Path $reportPath -Text $res.Markdown
Write-Host ("audit_consensus: 一致 {0} 条 / 不一致 {1} 条 | 报告 {2}" -f $res.Agree, $res.Disagree, $reportPath) -ForegroundColor $(if ($res.Ok) { 'Green' } else { 'Yellow' })
if ($res.Ok) {
  Write-Host 'audit_consensus: 三方逐条一致，本次会诊结论成立（0.9 第 3 条）。' -ForegroundColor Green
  exit 0
}
if ($Round -ge 3) {
  Write-Host 'audit_consensus: 已达第 3 轮仍未一致，按 0.9 第 4 条登记"会诊未决"交所有者裁决。' -ForegroundColor Red
  exit 1
}
Write-Host ("audit_consensus: 存在不一致，按 0.9 第 4 条用 -Round {0} -Previous <本轮三方 JSON> 复核。" -f ($Round + 1)) -ForegroundColor Yellow
exit 1