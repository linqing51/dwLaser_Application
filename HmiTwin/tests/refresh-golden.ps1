$ErrorActionPreference = 'Stop'
$model = Invoke-RestMethod 'http://localhost:8777/api/model'
$rows = foreach ($p in $model.pages) {
  [pscustomobject]@{ id = $p.id; name = $p.name; w = $p.w; h = $p.h; controls = $p.controls.Count }
}
$rows | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $PSScriptRoot 'golden-pages.json') -Encoding UTF8
Write-Host ("Wrote " + $rows.Count + " pages to golden-pages.json")
