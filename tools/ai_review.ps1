# ----------------------------------------------------------------------------
# ai_review.ps1 - 本地 AI 复核调用入口（AI_RULES 第 25 章本地模型交叉复核）
# 用途: 规则文件审核 / 按规则对代码做全面审计时的本地模型交叉复核(AI_RULES 第 25 章)。
#        本地默认模型 qwen3.8-flash-next-iq3_s；可选 -Profile qwen4 与 tools\audit_consensus.ps1
#        的三方会诊辅助(0.9，非强制)共用单模型调用能力。
# 用法:
#   tools\ai_review.ps1 -Probe                                  # 只做候选链路 /health 连通性探测
#   tools\ai_review.ps1 -PromptFile out\audit_draft.md -OutFile out\audit_review.md
#   tools\ai_review.ps1 -Prompt "复核这段结论: ..."              # 小体量直接传文本
#   tools\ai_review.ps1 -PromptFile x.md -MaxTokens 16384 -Temperature 0.3
#   tools\ai_review.ps1 -PromptFile x.md -BaseUrl http://192.168.11.125:8080/v1
#   tools\ai_review.ps1 -Profile qwen4 -PromptFile x.md -OutFile out\q4.md   # 可选会诊辅助档位
#   tools\ai_review.ps1 -PromptFile x.md -AuthScheme x-api-key              # 鉴权头改用 x-api-key（25.6）
# 说明:
#   - 默认（qwen38）端点按 本机 127.0.0.1 -> 内网 192.168.11.125 -> 公网 47.122.104.97 顺序探测; -Probe 的 /health 200 仅证明 HTTP 可达
#   - 送审前必须 /health 200 且带鉴权 GET /v1/models: 目标模型 id 匹配、status.value=loaded、记录 context_length(或 max_model_len)并据此估算窗口
#   - 窗口取当次 /v1/models 实测值; 单次 max_tokens 默认 8192(上限 32768); 硬约束 prompt_tokens + max_tokens <= 实测窗口; /v1/models 查询超时由 -ModelsTimeoutSec 控制(默认 30 s), /health 仍用短探活超时
#   - 并发 2 槽位, 第 3 路排队; 默认超时 900 s, 复核不得低于 600 s; 超时按 AI_RULES 25.10 在 600..1200 s 内重试一次; HTTP 408/504 属服务端已响应, 不按本地超时重试; 仅本地超时异常按该条重试一次
#   - qwen4 档位仅供可选三方会诊辅助/排障；其公网候选为 47.122.104.97:8081，-AllowLan 才追加内网/本机回退
#   - 鉴权 -AuthScheme 支持 Bearer(默认) 与 x-api-key（AI_RULES 25.6）
#   - 密钥严禁入库(公开仓库): 读取顺序 -ApiKey -> 环境变量 STRATA_AI_KEY -> %LOCALAPPDATA%\dwLaser\strata_ai_key.txt
#   - 退出码: 0=成功 1=服务返回错误 2=参数/环境错误
# ----------------------------------------------------------------------------
param(
  [string]$Prompt,
  [string]$PromptFile,
  [string]$OutFile,
  [int]$MaxTokens = 8192,
  [double]$Temperature = 0.3,
  [double]$TopP = 0.9,
  [ValidateSet('qwen38', 'qwen4')]
  [string]$Profile = 'qwen38',
  [string]$Model,
  [string]$BaseUrl,
  [int]$TimeoutSec = 900,
  [int]$ModelsTimeoutSec = 30,
  [string]$ApiKey,
  [switch]$Probe,
  [switch]$KeepReasoning,
  [switch]$AllowLan,
  [switch]$AllowTruncate,
  [ValidateSet('Bearer', 'x-api-key')]
  [string]$AuthScheme = 'Bearer'
)

$ErrorActionPreference = 'Stop'

# 版本守卫: 本脚本含中文且按 PowerShell 7 编写; 5.1 对无 BOM 的 UTF-8 会按 GBK 误读而解析失败
if ($PSVersionTable.PSVersion.Major -lt 7) {
  Write-Host 'ai_review: 本脚本需要 PowerShell 7 运行，请改用 pwsh（pwsh tools\ai_review.ps1）。' -ForegroundColor Yellow
  Write-Host 'ai_review: PowerShell 7 or newer is required; run this script with pwsh.'
  exit 2
}

# 复核档位: 默认 qwen38 遵循本地 AI_RULES 25.6 的 本机 -> 内网 -> 公网 候选顺序;
# qwen4 仅用于可选三方会诊辅助工具(AI_RULES 0.9)或排障, 默认公网, -AllowLan 才追加内网/本机回退。
$profiles = @{
  qwen38 = @{
    Model      = 'qwen3.8-flash-next-iq3_s'
    Label      = 'Qwen3.8-Flash-Next IQ3_S'
    Budget     = 0
    Candidates = @(
      @{ Url = 'http://127.0.0.1:8080/v1';       Probe = 2 },
      @{ Url = 'http://192.168.11.125:8080/v1';  Probe = 4 },
      @{ Url = 'http://47.122.104.97:8080/v1';   Probe = 8 }
    )
    LanCandidates = @()
  }
  qwen4 = @{
    Model      = 'qwen4-35b-a3b'
    Label      = 'Qwen4-35B-A3B'
    Budget     = 491520
    Candidates = @(
      @{ Url = 'http://47.122.104.97:8081/v1';  Probe = 8 }
    )
    LanCandidates = @(
      @{ Url = 'http://192.168.11.148:8080/v1'; Probe = 4 },
      @{ Url = 'http://127.0.0.1:8080/v1';      Probe = 2 }
    )
  }
}
$prof = $profiles[$Profile]
if (-not $Model) { $Model = $prof.Model }
$candidates = @($prof.Candidates)
if ($AllowLan) { $candidates = @($candidates) + @($prof.LanCandidates) }

# 鉴权头: 默认 Bearer（与既有调用一致）；-AuthScheme x-api-key 时按 25.6 改用 x-api-key 头
function New-AuthHeaders([string]$Key, [string]$Scheme) {
  if ($Scheme -eq 'x-api-key') { return @{ 'x-api-key' = $Key } }
  return @{ Authorization = "Bearer $Key" }
}

function Test-Health {
  param([string]$V1, [int]$ProbeSec)
  $root = ($V1 -replace '/v1$', '')
  try {
    $r = Invoke-WebRequest -Uri "$root/health" -TimeoutSec $ProbeSec -UseBasicParsing
    return ($r.StatusCode -eq 200)
  } catch {
    return $false
  }
}

if ($Probe) {
  foreach ($c in $candidates) {
    $ok = Test-Health -V1 $c.Url -ProbeSec $c.Probe
    $tag = if ($ok) { 'OK   ' } else { 'FAIL ' }
    Write-Host ("{0}{1}" -f $tag, $c.Url) -ForegroundColor $(if ($ok) { 'Green' } else { 'DarkGray' })
  }
  $hit = $candidates | Where-Object { Test-Health -V1 $_.Url -ProbeSec $_.Probe } | Select-Object -First 1
  if (-not $hit) {
    Write-Host "ai_review: 所选档位（$Profile）无可用端点（候选链路均不通）。按 AI_RULES 第 25 章第 10 条按“本地复核未执行”处理。" -ForegroundColor Red
    exit 1
  }
  Write-Host "ai_review: 可用端点 = $($hit.Url)" -ForegroundColor Green
  Write-Host 'ai_review: /health 200 仅证明 HTTP 可达；送审时脚本会按 AI_RULES 25.6 用带鉴权 /v1/models 校验模型 ID、loaded 与窗口。' -ForegroundColor DarkGray
  exit 0
}

if ($TimeoutSec -lt 600) {
  Write-Host 'ai_review: TimeoutSec 不得低于 600 s（AI_RULES 第 25 章第 7 条）。' -ForegroundColor Red
  exit 2
}
if ($ModelsTimeoutSec -lt 1) {
  Write-Host 'ai_review: ModelsTimeoutSec 必须不小于 1 s（/v1/models 查询超时）。' -ForegroundColor Red
  exit 2
}

# ---------------- 密钥解析（严禁入库） ----------------
$keyFile = Join-Path $env:LOCALAPPDATA 'dwLaser\strata_ai_key.txt'
if (-not $ApiKey) { $ApiKey = $env:STRATA_AI_KEY }
if (-not $ApiKey -and [IO.File]::Exists($keyFile)) {
  $ApiKey = ([IO.File]::ReadAllText($keyFile)).Trim()
}
if (-not $ApiKey) {
  Write-Host "ai_review: 缺少 API Key。请设环境变量 STRATA_AI_KEY，或写入 $keyFile（该文件在仓库外，切勿把 Key 提交到本公开仓库）。" -ForegroundColor Red
  exit 2
}
$headers = New-AuthHeaders $ApiKey $AuthScheme

function Get-ReviewModel {
  param([string]$V1, [int]$ModelsTimeoutSec, [string]$ModelName)
  try {
    $modelsResp = Invoke-WebRequest -Uri "$V1/models" -Headers $headers -TimeoutSec $ModelsTimeoutSec -UseBasicParsing
    if ($modelsResp.StatusCode -ne 200) { return $null }
    $body = $modelsResp.Content | ConvertFrom-Json
    $items = @($body.data)
    $entry = $null
    foreach ($m in $items) {
      if ($m.id -eq $ModelName -or ($Profile -eq 'qwen4' -and $m.id -like "$ModelName*")) { $entry = $m; break }
    }
    if (-not $entry) {
      $ids = @($items | ForEach-Object { $_.id }) -join ', '
      Write-Host ("ai_review: {0} /v1/models 无目标模型 {1}（可用: {2}）。" -f $V1, $ModelName, $ids) -ForegroundColor Yellow
      return $null
    }
    $statusVal = $null
    if ($null -ne $entry.status) {
      if ($entry.status -is [string]) { $statusVal = [string]$entry.status }
      elseif ($entry.status.value) { $statusVal = [string]$entry.status.value }
    }
    if ($statusVal -ne 'loaded') {
      Write-Host ("ai_review: {0} 的模型 {1} 当前 status={2}（须为 loaded）。" -f $V1, $ModelName, $statusVal) -ForegroundColor Yellow
      return $null
    }
    $ctx = 0
    if ($entry.context_length) { $ctx = [int]$entry.context_length }
    elseif ($entry.max_model_len) { $ctx = [int]$entry.max_model_len }
    elseif ($entry.model_card -and $entry.model_card.context_length) { $ctx = [int]$entry.model_card.context_length }
    elseif ($entry.model_card -and $entry.model_card.max_model_len) { $ctx = [int]$entry.model_card.max_model_len }
    if ($ctx -le 0) {
      Write-Host ("ai_review: {0} 的模型 {1} 响应缺少 context_length/max_model_len，无法确认窗口。" -f $V1, $ModelName) -ForegroundColor Yellow
      return $null
    }
    return [pscustomobject]@{ Model = $entry.id; Status = $statusVal; ContextWindow = $ctx }
  } catch {
    Write-Host ("ai_review: {0} /v1/models 查询失败：{1}" -f $V1, $_.Exception.Message) -ForegroundColor Yellow
    return $null
  }
}

# ---------------- 端点解析（/health + /v1/models，AI_RULES 25.6/25.8） ----------------
$endpoint = $null
$ctxWindow = 0
$modelEntry = $null
$endpointCandidates = @($candidates)
if ($BaseUrl) {
  if ($BaseUrl -notmatch '/v1$') { Write-Host 'ai_review: BaseUrl 必须带 /v1 后缀（否则 404）。' -ForegroundColor Red; exit 2 }
  $endpointCandidates = @(@{ Url = $BaseUrl; Probe = 10 })
}
foreach ($c in $endpointCandidates) {
  if (-not (Test-Health -V1 $c.Url -ProbeSec $c.Probe)) { continue }
  $mi = Get-ReviewModel -V1 $c.Url -ModelsTimeoutSec $ModelsTimeoutSec -ModelName $Model
  if ($mi) { $endpoint = $c.Url; $ctxWindow = $mi.ContextWindow; $modelEntry = $mi; break }
  Write-Host ("ai_review: {0} 的 /v1/models 未见 loaded 的目标模型 {1} 或无窗口字段，跳过。" -f $c.Url, $Model) -ForegroundColor Yellow
}
if (-not $endpoint) {
  Write-Host 'ai_review: 无匹配可用端点（须 /health 200 且 /v1/models 中目标模型 ID 匹配、loaded 并有窗口）。按 AI_RULES 第 25 章第 10 条按“本地模型复核未执行”处理。' -ForegroundColor Red
  exit 1
}

# ---------------- 待复核材料 ----------------
if ($PromptFile) {
  if (-not [IO.File]::Exists($PromptFile)) { Write-Host "ai_review: 找不到 $PromptFile" -ForegroundColor Red; exit 2 }
  $text = [IO.File]::ReadAllText($PromptFile, [Text.UTF8Encoding]::new($false))
} elseif ($Prompt) {
  $text = $Prompt
} else {
  Write-Host 'ai_review: 需要 -Prompt 或 -PromptFile。' -ForegroundColor Red
  exit 2
}

if ($MaxTokens -lt 1 -or $MaxTokens -gt 32768) {
  Write-Host 'ai_review: MaxTokens 必须在 1..32768（服务端单请求输出上限）。' -ForegroundColor Red
  exit 2
}

# 粗估 token 数(中文约 1 字 1 token, 英文约 4 字 1 token, 取偏保守的 1.2 字/token)
# qwen4 可选档位预留 32K 输出预算(服务端超窗会缩 max_tokens, 可能截短输出); qwen38 用实测窗口。
$budgetWindow = if ($prof.Budget -gt 0) { [Math]::Min($ctxWindow, [int]$prof.Budget) } else { $ctxWindow }
$estTokens = [int]($text.Length / 1.2)
if ($estTokens + $MaxTokens -gt $budgetWindow) {
  Write-Host ("ai_review: 估计输入 {0} token + 输出 {1} 超预算窗口 {2}（{3} /v1/models 当次实测，预算上限 {4}），请拆分材料后再送或改用窗口足够的端点。" -f $estTokens, $MaxTokens, $budgetWindow, $endpoint, $ctxWindow) -ForegroundColor Red
  exit 2
}

# ---------------- 请求 ----------------
$payload = [ordered]@{
  model       = $Model
  messages    = @(@{ role = 'user'; content = $text })
  max_tokens  = $MaxTokens
  temperature = $Temperature
  top_p       = $TopP
  stream      = $false
}
$json = $payload | ConvertTo-Json -Depth 8 -Compress
$bodyBytes = [Text.UTF8Encoding]::new($false).GetBytes($json)

$resp = $null
$sw = [Diagnostics.Stopwatch]::StartNew()
$retryTimeout = [Math]::Min($TimeoutSec, 1200)
for ($attempt = 0; $attempt -lt 2; $attempt++) {
  $attemptTimeout = if ($attempt -eq 0) { $TimeoutSec } else { $retryTimeout }
  try {
    $resp = Invoke-RestMethod -Method Post -Uri "$endpoint/chat/completions" -Headers $headers `
      -ContentType 'application/json; charset=utf-8' -Body $bodyBytes -TimeoutSec $attemptTimeout
    break
  } catch {
    $ex = $_.Exception
    $isTimeout = $false
    $httpStatus = 0
    $cur = $ex
    while ($cur) {
      if ($cur -is [System.TimeoutException] -or $cur -is [System.OperationCanceledException]) { $isTimeout = $true; break }
      if ($cur.PSObject.Properties['Response'] -and $cur.Response) {
        try { $httpStatus = [int]$cur.Response.StatusCode } catch { }
        if ($httpStatus -gt 0) { break }
      }
      $cur = $cur.InnerException
    }
    if (-not $isTimeout -and $ex.Message -match '(?i)timed?\s*out|timeout|canceled due to the configured') { $isTimeout = $true }
    if ($httpStatus -in @(408, 504)) { $isTimeout = $false }
    if ($isTimeout -and $attempt -eq 0) {
      Write-Host ("ai_review: 第 1 次请求 {0} s 未返回（超时），按 AI_RULES 第 25 章第 10 条以 {1} s 重试一次。" -f $attemptTimeout, $retryTimeout) -ForegroundColor Yellow
      continue
    }
    $sw.Stop()
    $msg = $ex.Message
    if ($_.ErrorDetails -and $_.ErrorDetails.Message) { $msg = $_.ErrorDetails.Message }
    Write-Host ("ai_review: 请求失败（第 {0} 次，累计 {1} s）：{2}" -f ($attempt + 1), [int]$sw.Elapsed.TotalSeconds, $msg) -ForegroundColor Red
    if ($isTimeout) {
      Write-Host 'ai_review: 已按超时规则重试一次仍无返回；按 AI_RULES 第 25 章第 10 条按“本地模型复核未执行”受阻登记，不得宣称复核完成。' -ForegroundColor Red
    } elseif ($httpStatus -in @(408, 504)) {
      Write-Host ("ai_review: 服务端返回 HTTP {0}，属服务已响应而非本地超时，不重试。" -f $httpStatus) -ForegroundColor Yellow
    } else {
      Write-Host 'ai_review: 401=Key 错；404=BaseUrl 缺 /v1；400=输入+max_tokens 超实测窗口；非本地超时不重试。'
    }
    exit 1
  }
}
$sw.Stop()

$content  = $resp.choices[0].message.content
$reasoning = $resp.choices[0].message.reasoning_content
$usage = $resp.usage

Write-Host ("ai_review: 完成 {0} s | endpoint={1} | model={2}" -f [int]$sw.Elapsed.TotalSeconds, $endpoint, $Model) -ForegroundColor Green
if ($usage) {
  Write-Host ("ai_review: tokens prompt={0} completion={1} total={2}" -f $usage.prompt_tokens, $usage.completion_tokens, $usage.total_tokens) -ForegroundColor Green
}
if ($reasoning -and $reasoning.Length -gt 0) {
  Write-Host ("ai_review: reasoning_content {0} 字已折叠（默认不并入正文）。" -f $reasoning.Length) -ForegroundColor DarkGray
}
if (-not $content -or $content.Trim().Length -eq 0) {
  Write-Host 'ai_review: content 为空（可能被截断或仅返回思考内容），请降低 MaxTokens/缩短材料重试。' -ForegroundColor Red
  exit 1
}

# 审计 TOOL-03: 原实现只判 content 非空, 被 max_tokens 截断的半截结论会当成功返回,
# 25 章复核结论可能缺尾(结论/条款引用被切掉)。finish_reason!=stop 或 completion 撞上限一律判截断。
$finishReason = $resp.choices[0].finish_reason
$hitTokenCap = ($usage -and ([int]$usage.completion_tokens -ge $MaxTokens))
$truncated = (($finishReason -and $finishReason -ne 'stop') -or $hitTokenCap)
if ($truncated) {
  $why = @()
  if ($finishReason -and $finishReason -ne 'stop') { $why += "finish_reason=$finishReason" }
  if ($hitTokenCap) { $why += "completion_tokens=$($usage.completion_tokens) >= max_tokens=$MaxTokens" }
  $truncNote = '【截断】' + ($why -join ', ')
  if (-not $AllowTruncate) {
    Write-Host ("ai_review: 复核输出被截断（{0}），结论不完整，判定失败。请降 -MaxTokens 之外的手段：缩短材料或分段复核；确需保留残缺稿加 -AllowTruncate。" -f $truncNote) -ForegroundColor Red
    exit 1
  }
  Write-Host ("ai_review: 警告 复核输出被截断（{0}），按 -AllowTruncate 仍写出，结论不完整不得直接引用。" -f $truncNote) -ForegroundColor Yellow
} else {
  $truncNote = ''
}

# ---------------- 输出 ----------------
$stamp = Get-Date -Format 'yyyy-MM-dd HH:mm:ss'
$sb = [Text.StringBuilder]::new()
[void]$sb.AppendLine("# 本地 AI 复核意见（$Model）")
[void]$sb.AppendLine('')
[void]$sb.AppendLine("- 调用时间: $stamp")
$endpointTag = if ($endpoint -like 'http://47.122.104.97:*') { '（公网 / 明文 HTTP（frp tcp））' } else { '' }
[void]$sb.AppendLine("- 端点: $endpoint$endpointTag")
[void]$sb.AppendLine("- 模型: $Model (loaded=$($modelEntry.Status), temperature=$Temperature, top_p=$TopP, max_tokens=$MaxTokens)")
[void]$sb.AppendLine("- 窗口: context_length=$ctxWindow（$endpoint /v1/models 当次实测）")
if ($usage) { [void]$sb.AppendLine("- tokens: prompt=$($usage.prompt_tokens) completion=$($usage.completion_tokens) total=$($usage.total_tokens)") }
if ($truncNote) { [void]$sb.AppendLine("- 完整性: $truncNote（结论可能缺尾，不得作为定稿引用）") }
if ($PromptFile) { [void]$sb.AppendLine("- 待复核材料: $PromptFile") }
[void]$sb.AppendLine('')
[void]$sb.AppendLine('## 复核意见')
[void]$sb.AppendLine('')
[void]$sb.AppendLine($content.Trim())
if ($KeepReasoning -and $reasoning) {
  [void]$sb.AppendLine('')
  [void]$sb.AppendLine('## 思考过程（reasoning_content，仅存档）')
  [void]$sb.AppendLine('')
  [void]$sb.AppendLine($reasoning.Trim())
}
$outText = $sb.ToString() -replace "`r`n", "`n" -replace "`n", "`r`n"

if ($OutFile) {
  $dir = Split-Path -Parent $OutFile
  if ($dir -and -not [IO.Directory]::Exists($dir)) { [IO.Directory]::CreateDirectory($dir) | Out-Null }
  [IO.File]::WriteAllText($OutFile, $outText, [Text.UTF8Encoding]::new($false))
  Write-Host "ai_review: 已写入 $OutFile" -ForegroundColor Green
} else {
  Write-Output $outText
}
exit 0
