# ----------------------------------------------------------------------------
# ai_review.ps1 - 本地 AI 复核服务(Qwen3.8-Flash-Next IQ3_S)调用入口
# 用途: 规则文件审核 / 按规则对代码做全面审计时的强制交叉复核(AI_RULES 第 25 章)
# 用法:
#   tools\ai_review.ps1 -Probe                                  # 只做端点连通性探测
#   tools\ai_review.ps1 -PromptFile out\audit_draft.md -OutFile out\audit_review.md
#   tools\ai_review.ps1 -Prompt "复核这段结论: ..."              # 小体量直接传文本
#   tools\ai_review.ps1 -PromptFile x.md -MaxTokens 16384 -Temperature 0.3
#   tools\ai_review.ps1 -PromptFile x.md -BaseUrl http://192.168.11.125:8080/v1
# 说明:
#   - 端点按 本机 127.0.0.1 -> 内网 192.168.11.125 -> 公网 47.122.104.97 顺序探测, 取首个 /health 为 200 的
#   - 服务窗口 524288; 单次 max_tokens 默认 8192(上限 32768); 硬约束 prompt_tokens + max_tokens <= 524288
#   - 并发 2 槽位, 第 3 路排队; 默认超时 900 s(480K 输入 prefill 约 191 s + 32K 满输出约 468 s ~= 660 s, 600 s 会先超时)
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
  [string]$Model = 'qwen3.8-flash-next-iq3_s',
  [string]$BaseUrl,
  [int]$TimeoutSec = 900,
  [string]$ApiKey,
  [switch]$Probe,
  [switch]$KeepReasoning
)

$ErrorActionPreference = 'Stop'

# 版本守卫: 本脚本含中文且按 PowerShell 7 编写; 5.1 对无 BOM 的 UTF-8 会按 GBK 误读而解析失败
if ($PSVersionTable.PSVersion.Major -lt 7) {
  Write-Host 'ai_review: 本脚本需要 PowerShell 7 运行，请改用 pwsh（pwsh tools\ai_review.ps1）。' -ForegroundColor Yellow
  Write-Host 'ai_review: PowerShell 7 or newer is required; run this script with pwsh.'
  exit 2
}

$ctxWindow = 524288
$candidates = @(
  @{ Url = 'http://127.0.0.1:8080/v1';       Probe = 2 },
  @{ Url = 'http://192.168.11.125:8080/v1';  Probe = 4 },
  @{ Url = 'http://47.122.104.97:8080/v1';   Probe = 8 }
)

function Test-Endpoint {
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
    $ok = Test-Endpoint -V1 $c.Url -ProbeSec $c.Probe
    $tag = if ($ok) { 'OK   ' } else { 'FAIL ' }
    Write-Host ("{0}{1}" -f $tag, $c.Url) -ForegroundColor $(if ($ok) { 'Green' } else { 'DarkGray' })
  }
  $hit = $candidates | Where-Object { Test-Endpoint -V1 $_.Url -ProbeSec $_.Probe } | Select-Object -First 1
  if (-not $hit) {
    Write-Host 'ai_review: 无可用端点（三条链路均不通）。按 AI_RULES 第 25 章第 10 条按“本地复核未执行”处理。' -ForegroundColor Red
    exit 1
  }
  Write-Host "ai_review: 可用端点 = $($hit.Url)" -ForegroundColor Green
  exit 0
}

# ---------------- 端点解析 ----------------
if ($BaseUrl) {
  if ($BaseUrl -notmatch '/v1$') { Write-Host 'ai_review: BaseUrl 必须带 /v1 后缀（否则 404）。' -ForegroundColor Red; exit 2 }
  $endpoint = $BaseUrl
} else {
  $endpoint = $null
  foreach ($c in $candidates) {
    if (Test-Endpoint -V1 $c.Url -ProbeSec $c.Probe) { $endpoint = $c.Url; break }
  }
  if (-not $endpoint) {
    Write-Host 'ai_review: 无可用端点（127.0.0.1 / 内网 / 公网均不通）。' -ForegroundColor Red
    exit 1
  }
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
$estTokens = [int]($text.Length / 1.2)
if ($estTokens + $MaxTokens -gt $ctxWindow) {
  Write-Host ("ai_review: 估计输入 {0} token + 输出 {1} 超窗口 {2}，请拆分材料后再送。" -f $estTokens, $MaxTokens, $ctxWindow) -ForegroundColor Red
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

$headers = @{ Authorization = "Bearer $ApiKey" }
$sw = [Diagnostics.Stopwatch]::StartNew()
try {
  $resp = Invoke-RestMethod -Method Post -Uri "$endpoint/chat/completions" -Headers $headers `
    -ContentType 'application/json; charset=utf-8' -Body $bodyBytes -TimeoutSec $TimeoutSec
} catch {
  $sw.Stop()
  $msg = $_.Exception.Message
  if ($_.ErrorDetails -and $_.ErrorDetails.Message) { $msg = $_.ErrorDetails.Message }
  Write-Host ("ai_review: 请求失败（{0} s）：{1}" -f [int]$sw.Elapsed.TotalSeconds, $msg) -ForegroundColor Red
  Write-Host 'ai_review: 401=Key 错；404=BaseUrl 缺 /v1；400=输入+max_tokens 超 524288；超时=排队或长 prefill（可加大 -TimeoutSec）。'
  exit 1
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
[void]$sb.AppendLine('# 本地 AI 复核意见（Qwen3.8-Flash-Next IQ3_S）')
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
