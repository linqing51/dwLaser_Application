# ----------------------------------------------------------------------------
# ai_review.ps1 - 本地 AI 单模型调用入口(三方会诊的底层执行器)
# 用途: 规则文件审核 / 按规则对代码做全面审计时的三方会诊(AI_RULES 0.9 与第 25 章);
#       会诊编排(两路本地模型 + 豆包三方比对)用 tools\audit_consensus.ps1, 本脚本只负责单模型送审
# 用法:
#   tools\ai_review.ps1 -Probe                                  # 探测两路本地模型端点连通性
#   tools\ai_review.ps1 -Profile qwen4 -PromptFile x.md -OutFile out\q4.md
#   tools\ai_review.ps1 -PromptFile out\audit_draft.md -OutFile out\audit_review.md
#   tools\ai_review.ps1 -Prompt "复核这段结论: ..."              # 小体量直接传文本
#   tools\ai_review.ps1 -PromptFile x.md -MaxTokens 16384 -Temperature 0.3
#   tools\ai_review.ps1 -Profile qwen38 -BaseUrl http://192.168.11.125:8080/v1
#   tools\ai_review.ps1 -PromptFile x.md -AuthScheme x-api-key   # 鉴权头改用 x-api-key（25.8，默认 Bearer）
# 说明:
#   - -Profile 决定模型与端点候选: qwen38 = qwen3.8-flash-next-iq3_s(192.168.11.125, 公网 :8080),
#     qwen4 = qwen4-35b-a3b(192.168.11.148, 公网 :8081); 一律经公网 IP 连接(2026-12-17 定案),
#     端点判定用 GET /v1/models 是否列出该模型 ID(只看 /health 会把另一台服务误判成本模型);
#     -AllowLan 才把内网/本机加为回退候选(公网故障排查用), 默认不回退
#   - 服务窗口 524288; qwen4 客户端预算按 491520(预留 32K 输出, 服务端超窗会缩 max_tokens)
#   - 单次 max_tokens 默认 8192(上限 32768); 硬约束 prompt_tokens + max_tokens <= 窗口
#   - 并发各 2 槽位, 第 3 路排队; 默认超时 900 s, 下限 600 s(25.7); 超时按 25.11 重试一次(600..1200 s)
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
  [string]$ApiKey,
  [switch]$Probe,
  [switch]$KeepReasoning,
  [switch]$AllowLan,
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

# 超时下限守卫(25.7/25.11): 单次超时不得低于 600 s, 否则满窗长输出会被误判失败
if ($TimeoutSec -lt 600) {
  Write-Host 'ai_review: TimeoutSec 不得低于 600 s（AI_RULES 25.7：满窗长输出约需 5–8 分钟）。' -ForegroundColor Red
  exit 2
}

# ---------------- 密钥解析（严禁入库，探测与调用都要用） ----------------
$keyFile = Join-Path $env:LOCALAPPDATA 'dwLaser\strata_ai_key.txt'
if (-not $ApiKey) { $ApiKey = $env:STRATA_AI_KEY }
if (-not $ApiKey -and [IO.File]::Exists($keyFile)) {
  $ApiKey = ([IO.File]::ReadAllText($keyFile)).Trim()
}
if (-not $ApiKey) {
  Write-Host "ai_review: 缺少 API Key。请设环境变量 STRATA_AI_KEY，或写入 $keyFile（该文件在仓库外，切勿把 Key 提交到本公开仓库）。" -ForegroundColor Red
  exit 2
}

# ---------------- 模型档位（两台本地服务，模型 ID 与端点各一套） ----------------
# 2026-12-17 所有者定案: 一律经公网 IP 连接(47.122.104.97, frp tcp), 不走本机/内网;
# 仅当显式加 -AllowLan 时才把内网/本机作为回退候选(公网故障排查用), 不得默认回退
$profiles = @{
  qwen38 = @{
    Model      = 'qwen3.8-flash-next-iq3_s'
    Label      = 'Qwen3.8-Flash-Next IQ3_S (192.168.11.125, 公网 :8080)'
    Window     = 524288
    Budget     = 524288
    Candidates = @(
      @{ Url = 'http://47.122.104.97:8080/v1';  Probe = 8 }
    )
    LanCandidates = @(
      @{ Url = 'http://192.168.11.125:8080/v1'; Probe = 4 },
      @{ Url = 'http://127.0.0.1:8080/v1';      Probe = 2 }
    )
  }
  qwen4 = @{
    Model      = 'qwen4-35b-a3b'
    Label      = 'Qwen4-35B-A3B (192.168.11.148, 公网 :8081)'
    Window     = 524288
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
$ctxWindow = $prof.Window
$budgetWindow = $prof.Budget
$candidates = $prof.Candidates
if ($AllowLan) { $candidates = @($prof.Candidates) + @($prof.LanCandidates) }

# 健康判定: /v1/models 必须列出本档模型且 status.value 为 loaded;
# 不能只看 /health——同一内网里另一台服务在本机会把 127.0.0.1 误判成本模型
# 鉴权头: 默认 Bearer（与既有调用完全一致）；-AuthScheme x-api-key 时按 25.8 改用 x-api-key 头
function New-AuthHeaders([string]$Key, [string]$Scheme) {
  if ($Scheme -eq 'x-api-key') { return @{ 'x-api-key' = $Key } }
  return @{ Authorization = "Bearer $Key" }
}
function Test-Endpoint {
  param([string]$V1, [int]$ProbeSec, [string]$Key, [string]$ExpectModel, [hashtable]$Headers)
  try {
    $r = Invoke-RestMethod -Uri "$V1/models" -Headers $Headers -TimeoutSec $ProbeSec
  } catch {
    return $false
  }
  if (-not $r -or -not $r.data) { return $false }
  # 模型 ID 按前缀匹配: qwen4 服务端回全名 qwen4-35b-a3b-custom-qwen4-35b-uncensored-iq4xs
  $hit = $r.data | Where-Object { $_.id -like "$ExpectModel*" } | Select-Object -First 1
  if (-not $hit) { return $false }
  if ($hit.status -and $hit.status.value -and $hit.status.value -ne 'loaded') { return $false }
  return $true
}

if ($Probe) {
  $bad = 0
  foreach ($name in @('qwen38', 'qwen4')) {
    $p = $profiles[$name]
    Write-Host ("--- {0} | model={1}" -f $p.Label, $p.Model) -ForegroundColor Cyan
    $ok = $false
    foreach ($c in $p.Candidates) {
      if (-not $ok) {
        $ok = Test-Endpoint -V1 $c.Url -ProbeSec $c.Probe -Key $ApiKey -ExpectModel $p.Model -Headers (New-AuthHeaders $ApiKey $AuthScheme)
        $tag = if ($ok) { 'OK   ' } else { 'FAIL ' }
        Write-Host ("{0}{1}" -f $tag, $c.Url) -ForegroundColor $(if ($ok) { 'Green' } else { 'DarkGray' })
      }
    }
    if (-not $ok) {
      $bad++
      Write-Host ("ai_review: {0} 无可用端点/未 loaded。按 AI_RULES 25.11 记为受阻，不得以单方结论充数。" -f $p.Model) -ForegroundColor Red
    }
  }
  if ($bad -gt 0) { exit 1 }
  Write-Host 'ai_review: 两路本地模型均可用。' -ForegroundColor Green
  exit 0
}

# ---------------- 端点解析 ----------------
if ($BaseUrl) {
  if ($BaseUrl -notmatch '/v1$') { Write-Host 'ai_review: BaseUrl 必须带 /v1 后缀（否则 404）。' -ForegroundColor Red; exit 2 }
  $endpoint = $BaseUrl
} else {
  $endpoint = $null
  foreach ($c in $candidates) {
    if (Test-Endpoint -V1 $c.Url -ProbeSec $c.Probe -Key $ApiKey -ExpectModel $Model -Headers (New-AuthHeaders $ApiKey $AuthScheme)) { $endpoint = $c.Url; break }
  }
  if (-not $endpoint) {
    Write-Host ("ai_review: {0} 无可用端点（本机 / 内网 / 公网均不通或未 loaded）。" -f $Model) -ForegroundColor Red
    exit 1
  }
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
  Write-Host 'ai_review: MaxTokens 必须在 1..32768（客户端输出口径上限；服务端 limit.output=524280，留 32K 预算才有稳定输出）。' -ForegroundColor Red
  exit 2
}

# 粗估 token 数(中文约 1 字 1 token, 英文约 4 字 1 token, 取偏保守的 1.2 字/token)
# 预算窗口: qwen38 按 524288 硬约束, qwen4 按 491520 预留 32K 输出(服务端超窗会缩 max_tokens 截短输出)
$estTokens = [int]($text.Length / 1.2)
if ($estTokens + $MaxTokens -gt $budgetWindow) {
  Write-Host ("ai_review: 估计输入 {0} token + 输出 {1} 超预算窗口 {2}（模型 {3}），请拆分材料后再送。" -f $estTokens, $MaxTokens, $budgetWindow, $Model) -ForegroundColor Red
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

$headers = New-AuthHeaders $ApiKey $AuthScheme

# 超时判定: PS7 的 Invoke-RestMethod 走 HttpClient, 超时抛 TaskCanceled/OperationCanceled
function Test-IsTimeout([Management.Automation.ErrorRecord]$err) {
  $typeNames = @($err.Exception.GetType().FullName, $err.Exception.GetType().Name)
  if ($typeNames -match 'TaskCanceledException|OperationCanceledException') { return $true }
  if ($err.Exception.Message -match 'timed out|timeout|操作超时|已取消|canceled') { return $true }
  return $false
}

$resp = $null
$maxAttempts = 2  # 首次 + 超时重试一次(25.11)
for ($attempt = 1; $attempt -le $maxAttempts; $attempt++) {
  # 重试超时取 600..1200 s 区间内的值(25.11: 600 s≤T≤1200 s)
  $callTimeout = if ($attempt -eq 1) { $TimeoutSec } else { [Math]::Min($TimeoutSec, 1200) }
  $sw = [Diagnostics.Stopwatch]::StartNew()
  try {
    $resp = Invoke-RestMethod -Method Post -Uri "$endpoint/chat/completions" -Headers $headers `
      -ContentType 'application/json; charset=utf-8' -Body $bodyBytes -TimeoutSec $callTimeout
    $sw.Stop()
    break
  } catch {
    $sw.Stop()
    if ((Test-IsTimeout $_) -and $attempt -lt $maxAttempts) {
      $retryTimeout = [Math]::Min($TimeoutSec, 1200)
      Write-Host ("ai_review: 请求超时（{0} s，timeout={1}），按 25.11 重试一次（timeout={2}）。" -f [int]$sw.Elapsed.TotalSeconds, $callTimeout, $retryTimeout) -ForegroundColor Yellow
      continue
    }
    $msg = $_.Exception.Message
    if ($_.ErrorDetails -and $_.ErrorDetails.Message) { $msg = $_.ErrorDetails.Message }
    Write-Host ("ai_review: 请求失败（{0} s）：{1}" -f [int]$sw.Elapsed.TotalSeconds, $msg) -ForegroundColor Red
    Write-Host 'ai_review: 401=Key 错；404=BaseUrl 缺 /v1；400=输入+max_tokens 超窗口；超时重试后仍超时=按 25.11 记受阻。'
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

# ---------------- 输出 ----------------
$stamp = Get-Date -Format 'yyyy-MM-dd HH:mm:ss'
$sb = [Text.StringBuilder]::new()
[void]$sb.AppendLine(('# 本地 AI 会诊意见（{0}）' -f $prof.Label))
[void]$sb.AppendLine('')
[void]$sb.AppendLine("- 调用时间: $stamp")
[void]$sb.AppendLine("- 端点: $endpoint")
[void]$sb.AppendLine("- 模型: $Model (temperature=$Temperature, top_p=$TopP, max_tokens=$MaxTokens)")
if ($usage) { [void]$sb.AppendLine("- tokens: prompt=$($usage.prompt_tokens) completion=$($usage.completion_tokens) total=$($usage.total_tokens)") }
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
