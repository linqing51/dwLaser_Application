# ----------------------------------------------------------------------------
# cli_serial.ps1 - 一行调用调试串口 CLI, 替代每次重复的 SerialPort 样板代码
# 用法:
#   tools\cli_serial.ps1 "reg_bit 3168"
#   tools\cli_serial.ps1 @("system_info","reg_bit 12") -Wait 1500
#   tools\cli_serial.ps1 "reset_hmi" -Port COM2 -Baud 115200
# 说明: 只回显命令响应; 多条命令按顺序发送; 只读/写均透传, 写命令仍受固件门控。
# ----------------------------------------------------------------------------
param(
  [Parameter(Mandatory=$true)][string[]]$Command,
  [string]$Port = 'COM2',
  [int]$Baud = 115200,
  [int]$Wait = 1000,
  [int]$ReadTimeout = 1200
)

$ErrorActionPreference = 'Stop'
$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
$sp.ReadTimeout = $ReadTimeout
$sp.DtrEnable = $true
try {
  $sp.Open()
  Start-Sleep -Milliseconds 200
  foreach ($cmd in $Command) {
    $sp.DiscardInBuffer()
    $sp.Write($cmd + "`r`n")
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $sb = New-Object System.Text.StringBuilder
    while ($sw.ElapsedMilliseconds -lt $Wait) {
      try { [void]$sb.Append([char]$sp.ReadChar()) } catch { }
    }
    $resp = $sb.ToString().Trim()
    if ($resp) { Write-Host $resp }
  }
}
finally {
  if ($sp) { $sp.Close() }
}
