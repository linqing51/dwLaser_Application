# ----------------------------------------------------------------------------
# rules_index.ps1 - 核心规格文件索引与切片生成器（机械生成，不做语义判断）
# 用途: 把 AI_RULES / AGENTS / 病历列表页UI规格 / 工程质量门检查清单 拆成"章节表 + 行区间 + 关键词"
#       与逐章切片, 供任务开工时定点精读、供子 agent 并行通读(见 AI_RULES 第 26 章)
# 用法:
#   tools\rules_index.ps1                  # 重建索引与切片, 输出 out\rules_index\
#   tools\rules_index.ps1 -Check           # 只校验索引是否过期(源文件哈希变了退出码 1)
#   tools\rules_index.ps1 -CheckRefs      # 生成并校验质量门 6.1 编号引用索引(输出 out\rules_index\QUALITY_GATE_REFS.md)
#      # 未限定引用须指向现行坐标；紧邻标注 历史/已废止/已收口/原登记 的旧编号仅登记不校验
#   tools\rules_index.ps1 -NoSlices        # 只出索引, 不切块
#   tools\rules_index.ps1 -Files AI_RULES.md,AGENTS.md
# 说明:
#   - 索引是导航件, 不是规则; 与源文件冲突一律以源文件为准(AI_RULES 0.3)
#   - 代码围栏(```/~)内的 # 行按注释处理, 不当标题
#   - 退出码: 0=成功/索引 freshness 通过/引用校验通过, 1=索引过期或缺失/引用校验失败, 2=参数环境错误
# ----------------------------------------------------------------------------
param(
  [switch]$Check,
  [switch]$CheckRefs,
  [switch]$NoSlices,
  [string]$Root,
  [string]$OutDir,
  [string]$SliceDir,
  [string[]]$Files
)

$ErrorActionPreference = 'Stop'

# 版本守卫: 本脚本含中文且按 PowerShell 7 编写; 5.1 对无 BOM 的 UTF-8 会按 GBK 误读
if ($PSVersionTable.PSVersion.Major -lt 7) {
  Write-Host 'rules_index: 本脚本需要 PowerShell 7 运行，请改用 pwsh（pwsh tools\rules_index.ps1）。' -ForegroundColor Yellow
  exit 2
}

$repoRoot = if ($Root) { (Resolve-Path $Root).Path } else { Split-Path -Parent $PSScriptRoot }
$outDir   = if ($OutDir) { $OutDir } else { Join-Path $repoRoot 'out\rules_index' }
$sliceDir = if ($SliceDir) { $SliceDir } else { Join-Path $outDir 'slices' }
$indexFile = Join-Path $outDir 'RULES_INDEX.md'

if (-not $Files) {
  $Files = @(
    'AI_RULES.md',
    'AGENTS.md',
    'MCU_Application\Doc\病历列表页UI规格.md',
    'MCU_Application\Doc\工程质量门检查清单.md'
  )
}

function Get-Sha12 {
  param([string]$Path)
  $sha = [Security.Cryptography.SHA256]::Create()
  try { $h = $sha.ComputeHash([IO.File]::ReadAllBytes($Path)) } finally { $sha.Dispose() }
  return ([BitConverter]::ToString($h) -replace '-', '').Substring(0, 12).ToLower()
}

function Read-Lines {
  param([string]$Path)
  $t = [IO.File]::ReadAllText($Path, [Text.UTF8Encoding]::new($false))
  $t = $t -replace "`r`n", "`n"
  return ,($t -split "`n")
}

function Get-QualityGateRefsReport {
  param([string]$ProjectRoot)

  $issues = [Collections.Generic.List[string]]::new()
  $report = [Collections.Generic.List[string]]::new()
  $qgRel = 'MCU_Application/Doc/工程质量门检查清单.md'
  $qgPath = Join-Path $ProjectRoot $qgRel
  $archiveRel = 'MCU_Application/Doc/工程质量门6.1历史取证.md'
  $archivePath = Join-Path $ProjectRoot $archiveRel
  $activeDocs = @(
    'AI_RULES.md',
    'AGENTS.md',
    'AI速查卡.md',
    'MCU_Application/Doc/病历列表页UI规格.md',
    'MCU_Application/Doc/工程质量门检查清单.md',
    'MCU_Application/Doc/软件缺陷列表.md',
    'MCU_Application/Doc/待办-20261213HMI抖动与wfsw延时收口.md'
  )

  [void]$report.Add('<!-- rules_index_quality_gate_refs | 机械生成，请勿手改；用 tools\rules_index.ps1 -CheckRefs 生成并校验 -->')
  [void]$report.Add('')
  [void]$report.Add('# 质量门 6.1 交叉引用索引（自动生成）')
  [void]$report.Add('')
  [void]$report.Add('> 坐标 = 当前源文件 6.1 节的圈号条目（文件:行 + 编号）；本索引供机检与定位，不是规则，冲突以源文件为准。引用校验只纳入下列现行文档；未限定引用必须指向现行坐标，显式历史限定引用仅登记、不校验坐标，历史报告与归档中的旧编号不入表。')
  [void]$report.Add('')
  [void]$report.Add('## 一、现行 6.1 坐标')
  [void]$report.Add('')
  [void]$report.Add('| 编号 | 源位置 | 摘要 |')
  [void]$report.Add('|---|---|---|')

  $coords = @{}
  if (-not [IO.File]::Exists($qgPath)) {
    $issues.Add("缺少质量门清单: $qgRel")
  } else {
    $ql = Read-Lines $qgPath
    $in61 = $false
    $found = $false
    for ($i = 0; $i -lt $ql.Count; $i++) {
      $ln = $ql[$i]
      if (-not $in61) {
        if ($ln -match '^###\s+6\.1(?:\s|$)') { $in61 = $true; $found = $true }
        continue
      }
      if ($ln -match '^(#{1,3}\s+|---\s*$)') { break }
      if ($ln -match '^\s+-\s+([\u2460-\u2473])\s+(.+?)\s*$') {
        $num = $matches[1]
        $txt = $matches[2].Replace('|', '\|')
        if ($txt.Length -gt 72) { $txt = $txt.Substring(0, 72) + '…' }
        if ($coords.ContainsKey($num)) {
          $issues.Add("6.1 编号重复: $num (${qgRel}:$($i + 1))")
        } else {
          $coords[$num] = [pscustomobject]@{ Num = $num; Line = ($i + 1); Text = $txt }
        }
      }
    }
    if (-not $found) { $issues.Add("未找到 6.1 节: $qgRel") }
  }
  foreach ($c in @($coords.Values | Sort-Object Line)) {
    [void]$report.Add("| $($c.Num) | ${qgRel}:$($c.Line) | $($c.Text) |")
  }
  if ($coords.Count -eq 0) { [void]$report.Add('| （无） | — | 未解析到现行 6.1 圈号条目 |') }

  [void]$report.Add('')
  [void]$report.Add('## 二、现行文档引用核对（未限定历史标记）')
  [void]$report.Add('')
  [void]$report.Add('| 文档 | 行 | 原引用 | 解析编号 | 结果 |')
  [void]$report.Add('|---|---:|---|---|---|')
  $refCount = 0
  $okCount = 0
  $histRefCount = 0
  $histRows = [Collections.Generic.List[string]]::new()
  $histPrefix = '(?:历史(?:参考|引用|状态)?|已废止|已收口|原登记)\s*[：:（(]?\s*$'
  foreach ($rel in $activeDocs) {
    $path = Join-Path $ProjectRoot $rel
    if (-not [IO.File]::Exists($path)) { $issues.Add("缺少现行文档: $rel"); continue }
    $ll = Read-Lines $path
    for ($i = 0; $i -lt $ll.Count; $i++) {
      $ln = $ll[$i]
      foreach ($m in [regex]::Matches($ln, '(?:工程质量门|质量门)\s*6\.1\s*([\u2460-\u2473](?:\s*[/、,，]\s*[\u2460-\u2473])*)')) {
        $raw = $m.Value.Replace('|', '\|')
        $nums = @([regex]::Matches($m.Groups[1].Value, '[\u2460-\u2473]') | ForEach-Object { $_.Value })
        $prefix = if ($m.Index -gt 0) { $ln.Substring(0, $m.Index) } else { '' }
        $isHistoricalRef = $prefix -match $histPrefix
        foreach ($n in $nums) {
          if ($isHistoricalRef) {
            $histRefCount++
            [void]$histRows.Add("| $rel | $($i + 1) | $raw | $n | 已显式标注历史，仅登记 |")
            continue
          }
          $refCount++
          if ($coords.ContainsKey($n)) { $status = 'PASS'; $okCount++ }
          else { $status = 'FAIL（现行 6.1 无此坐标）'; $issues.Add("失效引用: ${rel}:$($i + 1) -> '$raw' (编号 $n)") }
          [void]$report.Add("| $rel | $($i + 1) | $raw | $n | $status |")
        }
      }
    }
  }
  if ($refCount -eq 0) { [void]$report.Add('| （无） | — | 未检出现行引用 | — | — |') }

  [void]$report.Add('')
  [void]$report.Add('## 三、显式历史引用登记（仅追溯，不校验坐标）')
  [void]$report.Add('')
  [void]$report.Add('| 文档 | 行 | 原引用 | 解析编号 | 结果 |')
  [void]$report.Add('|---|---:|---|---|---|')
  if ($histRows.Count -eq 0) {
    [void]$report.Add('| （无） | — | 无显式历史限定引用 | — | — |')
  } else {
    foreach ($hr in $histRows) { [void]$report.Add($hr) }
  }

  $archiveMarkerCount = 0
  if ([IO.File]::Exists($archivePath)) {
    $at = [IO.File]::ReadAllText($archivePath, [Text.UTF8Encoding]::new($false))
    $archiveMarkerCount = @([regex]::Matches($at, '(?m)^> \*\*历史状态，不作为当前验收依据｜H-\d{2}\*\*\s*$')).Count
  }
  if ($archiveMarkerCount -ne 6) { $issues.Add("历史归档状态标记应为 H-01..H-06 共 6 处，实得 $archiveMarkerCount 处") }

  [void]$report.Add('')
  [void]$report.Add('## 四、汇总')
  [void]$report.Add('')
  [void]$report.Add("- 现行 6.1 坐标：$(($coords.Values | Sort-Object Line | ForEach-Object { $_.Num }) -join ' ')（$($coords.Count) 个）")
  [void]$report.Add("- 现行文档：$($activeDocs.Count) 份；检出未限定圈号引用 $refCount 条，通过 $okCount 条；显式历史引用 $histRefCount 条（仅登记，不校验坐标）")
  [void]$report.Add("- 历史归档状态标记（仅统计，不作为引用目标）：$archiveMarkerCount 处")
  if ($issues.Count -gt 0) {
    [void]$report.Add('')
    [void]$report.Add('## 五、问题（退出码 1）')
    [void]$report.Add('')
    foreach ($it in $issues) { [void]$report.Add("- $it") }
  } else {
    [void]$report.Add('')
    [void]$report.Add('校验结果：PASS（退出码 0）。')
  }
  return [pscustomobject]@{
    Report = ($report -join "`n") + "`n"
    Issues = $issues
    RefCount = $refCount
    Passed = $okCount
    HistCount = $histRefCount
    CoordCount = $coords.Count
  }
}

function Get-Sections {
  param([string[]]$Lines)
  $heads = @()
  $inFence = $false
  for ($i = 0; $i -lt $Lines.Count; $i++) {
    $ln = $Lines[$i]
    if ($ln -match '^\s*(```|~~~)') { $inFence = -not $inFence; continue }
    if ($inFence) { continue }
    if ($ln -match '^(#{1,3})\s+(.+?)\s*$') {
      $heads += [pscustomobject]@{
        Level = $matches[1].Length
        Title = $matches[2]
        Start = ($i + 1)
      }
    }
  }
  if ($heads.Count -eq 0) { return @() }
  if ($heads[0].Start -gt 1) {
    $heads = @([pscustomobject]@{ Level = 1; Title = '(文件头)'; Start = 1 }) + $heads
  }
  $secs = @()
  for ($k = 0; $k -lt $heads.Count; $k++) {
    $end = if ($k + 1 -lt $heads.Count) { $heads[$k + 1].Start - 1 } else { $Lines.Count }
    $clauses = 0; $numbered = 0; $summary = ''
    $inF = $false
    $keyCount = @{}
    for ($i = $heads[$k].Start + 1; $i -le $end -and $i -le $Lines.Count; $i++) {
      $ln = $Lines[$i - 1]
      if ($ln -match '^\s*(```|~~~)') { $inF = -not $inF; continue }
      if ($inF) { continue }
      if ($ln -match '^\s{0,3}-\s+') {
        $clauses++
        if ($ln -match '^\s{0,3}-\s+\*\*\d') { $numbered++ }
        if (-not $summary -and $ln -notmatch '^\s*\|') {
          $summary = ($ln.Trim() -replace '^\-\s+', '' -replace '\*\*', '' -replace '`', '')
          if ($summary.Length -gt 52) { $summary = $summary.Substring(0, 52) + '…' }
        }
      }
      foreach ($m in [regex]::Matches($ln, '`([A-Za-z_][A-Za-z0-9_\.\-]{2,47})`')) {
        $tok = $m.Groups[1].Value
        $keyCount[$tok] = 1 + [int]$keyCount[$tok]
      }
    }
    $keys = ($keyCount.GetEnumerator() | Sort-Object Value -Descending | Select-Object -First 6).Name -join ' '
    $secs += [pscustomobject]@{
      Level = $heads[$k].Level; Title = $heads[$k].Title; Start = $heads[$k].Start; End = $end
      Clauses = $clauses; Numbered = $numbered; Summary = $summary; Keys = $keys; Tokens = $keyCount
    }
  }
  return ,$secs
}

$model = @()
foreach ($rel in $Files) {
  $path = Join-Path $repoRoot $rel
  if (-not [IO.File]::Exists($path)) { Write-Host "rules_index: 缺少源文件 $rel" -ForegroundColor Yellow; continue }
  $lines = Read-Lines $path
  $model += [pscustomobject]@{
    Rel = ($rel -replace '\\', '/')
    Path = $path
    Content = $lines
    Lines = $lines.Count
    KB = [int]((Get-Item $path).Length / 1KB)
    Sha = Get-Sha12 $path
    Sections = (Get-Sections $lines)
  }
}

if ($CheckRefs) {
  $refs = Get-QualityGateRefsReport -ProjectRoot $repoRoot
  if (-not [IO.Directory]::Exists($outDir)) { [IO.Directory]::CreateDirectory($outDir) | Out-Null }
  $encRefs = [Text.UTF8Encoding]::new($false)
  $refsOut = Join-Path $outDir 'QUALITY_GATE_REFS.md'
  [IO.File]::WriteAllText($refsOut, $refs.Report, $encRefs)
  Write-Host ("rules_index: 质量门 6.1 坐标 {0} 个，未限定引用 {1} 条（通过 {2} 条），显式历史引用 {3} 条；索引 {4}" -f $refs.CoordCount, $refs.RefCount, $refs.Passed, $refs.HistCount, $refsOut)
  if ($refs.Issues.Count -gt 0) {
    foreach ($it in $refs.Issues) { Write-Host ("REF  {0}" -f $it) -ForegroundColor Yellow }
    Write-Host 'rules_index: 质量门 6.1 引用校验失败。' -ForegroundColor Red
    exit 1
  }
  Write-Host 'rules_index: 质量门 6.1 引用校验通过。' -ForegroundColor Green
  exit 0
}

if ($Check) {
  if (-not [IO.File]::Exists($indexFile)) { Write-Host 'rules_index: 索引不存在，请先重建。' -ForegroundColor Red; exit 1 }
  $it = [IO.File]::ReadAllText($indexFile)
  $stale = 0
  foreach ($m in $model) {
    $pat = '<!-- src: ' + [regex]::Escape($m.Rel) + ' \| lines=(\d+) \| sha256=([0-9a-f]{12}) -->'
    if ($it -match $pat) {
      if ($matches[1] -ne "$($m.Lines)" -or $matches[2] -ne $m.Sha) {
        Write-Host ("STALE {0}（索引 {1}/{2} 行，现文件 {3}/{4} 行）" -f $m.Rel, $matches[1], $matches[2], $m.Lines, $m.Sha) -ForegroundColor Yellow
        $stale++
      } else { Write-Host ("OK    {0}" -f $m.Rel) -ForegroundColor Green }
    } else { Write-Host ("MISS  {0} 未登记" -f $m.Rel) -ForegroundColor Yellow; $stale++ }
  }
  if ($stale -gt 0) { Write-Host 'rules_index: 索引已过期，必须重建后再用（行号漂移会读错条款）。' -ForegroundColor Red; exit 1 }
  Write-Host 'rules_index: 索引与源文件一致。' -ForegroundColor Green
  exit 0
}

$sw = [Diagnostics.Stopwatch]::StartNew()
if (-not [IO.Directory]::Exists($outDir)) { [IO.Directory]::CreateDirectory($outDir) | Out-Null }
if (-not $NoSlices -and -not [IO.Directory]::Exists($sliceDir)) { [IO.Directory]::CreateDirectory($sliceDir) | Out-Null }

$enc = [Text.UTF8Encoding]::new($false)
$stamp = Get-Date -Format 'yyyy-MM-dd HH:mm:ss'
$sb = [Text.StringBuilder]::new()
[void]$sb.AppendLine('<!-- rules_index | generated 请勿手改；机械生成，不是规则；冲突以源文件为准 -->')
[void]$sb.AppendLine("<!-- generated: $stamp -->")
foreach ($m in $model) {
  [void]$sb.AppendLine("<!-- src: $($m.Rel) | lines=$($m.Lines) | sha256=$($m.Sha) -->")
}
[void]$sb.AppendLine('')
[void]$sb.AppendLine('# 规则索引（自动生成）')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('用法：先用本索引定位章节与行区间，再按 `AI_RULES.md` 0.2 第 6 项定点精读；行号仅在本索引校验通过（`tools\rules_index.ps1 -Check` 退出 0）时有效。')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('## 一、总览')
[void]$sb.AppendLine('')
[void]$sb.AppendLine('| 文件 | KB | 行数 | 章节 | 条目 | 编号条 | sha256 |')
[void]$sb.AppendLine('|---|---:|---:|---:|---:|---:|---|')
foreach ($m in $model) {
  $cl = ($m.Sections | Measure-Object -Property Clauses -Sum).Sum
  $nm = ($m.Sections | Measure-Object -Property Numbered -Sum).Sum
  [void]$sb.AppendLine("| $($m.Rel) | $($m.KB) | $($m.Lines) | $($m.Sections.Count) | $cl | $nm | $($m.Sha) |")
}

$symTab = @{}
foreach ($m in $model) {
  foreach ($s in $m.Sections) {
    if (-not $s.Tokens) { continue }
    foreach ($k in $s.Tokens.Keys) {
      $ref = "$($m.Rel):$($s.Start)"
      if (-not $symTab.ContainsKey($k)) { $symTab[$k] = @() }
      if ($symTab[$k] -notcontains $ref) { $symTab[$k] += $ref }
    }
  }
}

foreach ($m in $model) {
  [void]$sb.AppendLine('')
  [void]$sb.AppendLine("## $($m.Rel) 章节表（$($m.Lines) 行）")
  [void]$sb.AppendLine('')
  [void]$sb.AppendLine('| 行区间 | 级别 | 章节 | 条目 | 摘要 | 关键词 |')
  [void]$sb.AppendLine('|---|---|---|---:|---|---|')
  foreach ($s in $m.Sections) {
    $lvl = '#' * $s.Level
    $ttl = $s.Title -replace '\|', '\|'
    $sm = $s.Summary -replace '\|', '\|'
    [void]$sb.AppendLine("| $($s.Start)-$($s.End) | $lvl | $ttl | $($s.Clauses) | $sm | $($s.Keys) |")
  }
}

[void]$sb.AppendLine('')
[void]$sb.AppendLine('## 二、符号检索')
[void]$sb.AppendLine('')
$entries = $symTab.GetEnumerator() | Sort-Object { @($_.Value).Count } -Descending | Select-Object -First 400
$symSb = [Text.StringBuilder]::new()
[void]$symSb.AppendLine('<!-- rules_symbols | 机械生成；行号仅在 rules_index.ps1 -Check 通过时有效 -->')
[void]$symSb.AppendLine('')
[void]$symSb.AppendLine('# 符号检索（反引号标识符 → 出处）')
[void]$symSb.AppendLine('')
foreach ($e in $entries) {
  $refs = @($e.Value) | Select-Object -First 6
  $plus = if (@($e.Value).Count -gt 6) { ' (+' + (@($e.Value).Count - 6) + ')' } else { '' }
  [void]$symSb.AppendLine('- `' + $e.Key + '` — ' + ($refs -join ' / ') + $plus)
}
[IO.File]::WriteAllText((Join-Path $outDir 'RULES_SYMBOLS.md'), $symSb.ToString(), $enc)
[void]$sb.AppendLine(("同目录 ``RULES_SYMBOLS.md`` 收录 {0} 个符号（按引用次数排序，上限 400）；按符号查条款时只读该文件。" -f $entries.Count))

[void]$sb.AppendLine('')
[void]$sb.AppendLine('## 三、覆盖校验（并行通读的覆盖依据）')
[void]$sb.AppendLine('')
foreach ($m in $model) {
  $cursor = 1; $gaps = @()
  foreach ($s in $m.Sections) {
    if ($s.Start -gt $cursor) { $gaps += "$cursor..$($s.Start - 1)" }
    $cursor = [Math]::Max($cursor, $s.End + 1)
  }
  if ($cursor -le $m.Lines) { $gaps += "$cursor..$($m.Lines)" }
  $gapTxt = if ($gaps.Count -eq 0) { '连续覆盖 1..' + $m.Lines } else { '缺口 ' + ($gaps -join ',') }
  [void]$sb.AppendLine("- $($m.Rel)：$gapTxt（章节 $($m.Sections.Count) 段）")
}
[void]$sb.AppendLine('')
[void]$sb.AppendLine('> 并行通读时，切片之和必须等于上表行区间且无缺口；缺一段即判未通读（`AI_RULES.md` 第 26 章第 3 条）。')

[IO.File]::WriteAllText($indexFile, $sb.ToString(), $enc)

$sliceCount = 0
if (-not $NoSlices) {
  foreach ($m in $model) {
    if ($m.Lines -lt 12) { continue }
    $key = [IO.Path]::GetFileNameWithoutExtension($m.Rel)
    $seq = 0
    foreach ($s in $m.Sections) {
      if ($s.Level -gt 3) { continue }
      $seq++
      $slug = ($s.Title -replace '[\\/:*?"<>|\s]+', '_')
      if ($slug.Length -gt 36) { $slug = $slug.Substring(0, 36) }
      $name = ('{0}__{1:00}_{2}.md' -f $key, $seq, $slug)
      $body = [Text.StringBuilder]::new()
      $hdr = '<!-- 切片 {0} 行 {1}-{2} | sha256:{3} | 生成 {4} | 源文件为准 -->' -f $m.Rel, $s.Start, $s.End, $m.Sha, $stamp
      [void]$body.AppendLine($hdr)
      [void]$body.AppendLine('')
      for ($i = $s.Start; $i -le $s.End -and $i -le $m.Lines; $i++) { [void]$body.AppendLine($m.Content[$i - 1]) }
      [IO.File]::WriteAllText((Join-Path $sliceDir $name), $body.ToString(), $enc)
      $sliceCount++
    }
  }
}

$sw.Stop()
$idxKB = [int]((Get-Item $indexFile).Length / 1KB)
Write-Host ("rules_index: 索引 {0} KB，{1} 个源文件，{2} 个切片，耗时 {3} ms" -f $idxKB, $model.Count, $sliceCount, [int]$sw.Elapsed.TotalMilliseconds) -ForegroundColor Green
Write-Host "rules_index: $indexFile"
if (-not $NoSlices) { Write-Host "rules_index: 切片目录 $sliceDir" }
exit 0
