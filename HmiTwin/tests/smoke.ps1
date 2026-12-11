$ErrorActionPreference = 'Stop'
$base = 'http://localhost:8777'
$fail = 0
function Check($name, $cond, $detail) {
  if ($cond) { Write-Host ("PASS  " + $name) }
  else { Write-Host ("FAIL  " + $name + "  " + $detail) -ForegroundColor Red; $script:fail++ }
}
function Post($path, $body) {
  if ($null -eq $body) { return Invoke-RestMethod -Method Post -Uri ($base + $path) }
  return Invoke-RestMethod -Method Post -Uri ($base + $path) -ContentType 'application/json' -Body $body
}

$health = Invoke-RestMethod ($base + '/api/health')
Check 'bridge health' ($health.ok -eq $true) ($health | ConvertTo-Json -Compress)

$model = Invoke-RestMethod ($base + '/api/model')
$goldenPath = Join-Path $PSScriptRoot 'golden-pages.json'
if (Test-Path $goldenPath) {
  $golden = Get-Content -LiteralPath $goldenPath -Raw | ConvertFrom-Json
  Check 'page count matches golden' ($model.pages.Count -eq $golden.Count) ("model=" + $model.pages.Count + " golden=" + $golden.Count)
  foreach ($g in $golden) {
    $p = $model.pages | Where-Object { $_.id -eq $g.id } | Select-Object -First 1
    $ok = ($null -ne $p) -and ($p.name -eq $g.name) -and ($p.w -eq $g.w) -and ($p.h -eq $g.h) -and ($p.controls.Count -eq $g.controls)
    Check ("page " + $g.id + " " + $g.name) $ok ("model=" + ($p | ConvertTo-Json -Compress))
  }
} else {
  Check 'golden pages exist' $false 'run tests\refresh-golden.ps1 first'
}
$total = 0
foreach ($p in $model.pages) { $total += $p.controls.Count }
Check 'control total' ($total -eq 905) ("total=" + $total)

Post '/api/action?action=setPage' '{"page":7}' | Out-Null
Start-Sleep -Milliseconds 300
$s = Invoke-RestMethod ($base + '/api/state')
$p7key1 = ($s.controls | Where-Object { $_.id -eq 1 }).pressed
Check 'momentary password key starts released' ($p7key1 -eq $false) ("pressed=" + $p7key1)

Post '/api/action?action=setPage' '{"page":8}' | Out-Null
Start-Sleep -Milliseconds 300
$s = Invoke-RestMethod ($base + '/api/state')
$p8key1 = ($s.controls | Where-Object { $_.id -eq 1 }).pressed
Check 'new-password key starts released' ($p8key1 -eq $false) ("pressed=" + $p8key1)

Post '/api/action?action=setPage' '{"page":6}' | Out-Null
Start-Sleep -Milliseconds 300
$s = Invoke-RestMethod ($base + '/api/state')
Check 'switch to time page' ($s.page -eq 6) ("page=" + $s.page)

Post '/api/click?name=GDDC_PAGE_TIME_INPUT_KEY_SEL_YEAR' | Out-Null
foreach ($d in @('2','0','2','6')) { Post ('/api/click?name=GDDC_PAGE_TIME_INPUT_KEY_NUM_' + $d) | Out-Null }
$s = Invoke-RestMethod ($base + '/api/state')
$year = ($s.controls | Where-Object { $_.id -eq 20 }).text
Check 'year local input' ($year -eq '2026') ("year=" + $year)

Post '/api/click?name=GDDC_PAGE_TIME_INPUT_KEY_SEL_MINUTE' | Out-Null
Post '/api/click?name=GDDC_PAGE_TIME_INPUT_KEY_NUM_3' | Out-Null
Post '/api/click?name=GDDC_PAGE_TIME_INPUT_KEY_NUM_0' | Out-Null
$s = Invoke-RestMethod ($base + '/api/state')
$minute = ($s.controls | Where-Object { $_.id -eq 24 }).text
Check 'minute local input' ($minute -eq '30') ("minute=" + $minute)
$selMinute = ($s.controls | Where-Object { $_.id -eq 17 }).pressed
$selYear = ($s.controls | Where-Object { $_.id -eq 13 }).pressed
Check 'time selector mutually exclusive' ($selMinute -eq $true -and $selYear -eq $false) ("minute=" + $selMinute + " year=" + $selYear)

Post '/api/click?page=7&control=1' | Out-Null
Start-Sleep -Milliseconds 250
$frames = Invoke-RestMethod ($base + '/api/frames?tail=20')
$hasTx = ($frames | Where-Object { $_ -match 'TX button 7/1 1' }).Count -gt 0
Check 'password key sends button frame' $hasTx ($frames | Select-Object -Last 1)

$inject = Post '/api/inject' '{"type":"frame","hex":"EE B1 10 00 07 00 0F 31 FF FC FF FF"}'
Check 'inject frame accepted' ($inject.ok -eq $true) ($inject | ConvertTo-Json -Compress)
Start-Sleep -Milliseconds 200
$s = Invoke-RestMethod ($base + '/api/state')
$code = ($s.controls | Where-Object { $_.id -eq 15 }).text
Check 'injected text applies to page 7' ($s.page -eq 7 -and $code -eq '1') ("page=" + $s.page + " code=" + $code)

Post '/api/inject?type=drop&count=0' | Out-Null
Write-Host ''
if ($fail -eq 0) { Write-Host 'SMOKE PASS' -ForegroundColor Green; exit 0 }
Write-Host ("SMOKE FAIL: " + $fail) -ForegroundColor Red
exit 1
