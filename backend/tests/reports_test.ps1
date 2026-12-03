# Reports test: read-only checks on every report, including totals and the date rules.
# Needs the server running on http://localhost:8081. Run it after flow_test and ops_test so there is data.
#   .\tests\reports_test.ps1
$ErrorActionPreference = "Stop"
$base = "http://localhost:8081/api/v1"
$script:failed = 0

function Check($name, [bool]$ok)
{
    if ($ok) { Write-Host "PASS  $name" -ForegroundColor Green }
    else { Write-Host "FAIL  $name" -ForegroundColor Red; $script:failed++ }
}

# Runs the action and returns the error body text ("" when it succeeded).
function ErrorText([scriptblock]$action)
{
    try { & $action | Out-Null; return "" }
    catch { return [string]$_.ErrorDetails.Message }
}

# API money and kg are text like "45.000". Parse with the invariant culture so any Windows locale works.
function Dec($text)
{
    return [decimal]::Parse([string]$text, [Globalization.CultureInfo]::InvariantCulture)
}

# Sum of one decimal field over a list; null fields are skipped.
function SumOf($items, $field)
{
    $total = [decimal]0
    foreach ($i in $items) { if ($null -ne $i.$field) { $total += (Dec ($i.$field)) } }
    return $total
}

function CountOf($items)
{
    if ($null -eq $items) { return 0 }
    return @($items).Count
}

$secure = Read-Host "Password for admin" -AsSecureString
$pw = [System.Net.NetworkCredential]::new("", $secure).Password
$login = Invoke-RestMethod -Method Post -Uri "$base/auth/login" -ContentType "application/json" `
    -Body (@{ username = "admin"; password = $pw } | ConvertTo-Json)
$h = @{ Authorization = "Bearer $($login.data.token)" }
Check "login" ($null -ne $login.data.token)

$anon = ErrorText { Invoke-RestMethod -Uri "$base/reports/occupancy" }
Check "no token: refused" ($anon -ne "")

# Occupancy: free = capacity - used per room; totals add up.
$occ = (Invoke-RestMethod -Uri "$base/reports/occupancy" -Headers $h).data
Check "occupancy: has active rooms" ((CountOf $occ.rooms) -gt 0)
$badFree = @($occ.rooms | Where-Object { (Dec $_.capacity_kg) - (Dec $_.used_kg) -ne (Dec $_.free_kg) })
Check "occupancy: free = capacity - used on every room" ($badFree.Count -eq 0)
Check "occupancy: used adds up to total" ((SumOf $occ.rooms "used_kg") -eq (Dec $occ.total_used_kg))
Check "occupancy: capacity adds up to total" ((SumOf $occ.rooms "capacity_kg") -eq (Dec $occ.total_capacity_kg))

# Stock by product: items add up to the total.
$stock = (Invoke-RestMethod -Uri "$base/reports/stock" -Headers $h).data
Check "stock: items add up to total" ((SumOf $stock.items "kg") -eq (Dec $stock.total_kg))

# Entries: default period is the last 30 days; totals match the rows.
$entries = (Invoke-RestMethod -Uri "$base/reports/entries" -Headers $h).data
Check "entries: default period is 30 days" ($entries.period.days -eq 30)
Check "entries: count matches rows" ([int]$entries.count -eq (CountOf $entries.items))
Check "entries: kg adds up to total" ((SumOf $entries.items "kg") -eq (Dec $entries.total_kg))

# Explicit empty period: 2020 has no data, so 31 January has 0 entries and 31 days.
$jan = (Invoke-RestMethod -Uri "$base/reports/entries?from=2020-01-01&to=2020-01-31" -Headers $h).data
Check "entries: explicit period 2020-01 is empty, 31 days" (([int]$jan.count -eq 0) -and ($jan.period.days -eq 31))

# Exits: count matches, invoiced total matches the invoice amounts.
$exits = (Invoke-RestMethod -Uri "$base/reports/exits" -Headers $h).data
Check "exits: count matches rows" ([int]$exits.count -eq (CountOf $exits.items))
Check "exits: invoiced total adds up" ((SumOf $exits.items "total_amount") -eq (Dec $exits.invoiced_total))

# Invoices: total, paid and balance agree with the rows; no negative balance.
$inv = (Invoke-RestMethod -Uri "$base/reports/invoices" -Headers $h).data
Check "invoices: total adds up" ((SumOf $inv.items "total_amount") -eq (Dec $inv.total_amount))
Check "invoices: paid adds up" ((SumOf $inv.items "paid") -eq (Dec $inv.paid))
Check "invoices: balance = total - paid" ((Dec $inv.balance) -eq ((Dec $inv.total_amount) - (Dec $inv.paid)))
$negative = @($inv.items | Where-Object { (Dec $_.balance) -lt 0 })
Check "invoices: no negative balance" ($negative.Count -eq 0)

# Temperatures for today: readings + missing days = days in the period; out of range never above readings.
$today = (Get-Date).ToUniversalTime().AddHours(1).ToString("yyyy-MM-dd")
$temp = (Invoke-RestMethod -Uri "$base/reports/temperatures?from=$today&to=$today" -Headers $h).data
Check "temperatures: one day period" ($temp.period.days -eq 1)
Check "temperatures: has rooms" ((CountOf $temp.rooms) -gt 0)
$badTemp = @($temp.rooms | Where-Object { ([int]$_.readings + [int]$_.missing_days -ne [int]$_.period_days) -or ([int]$_.out_of_range -gt [int]$_.readings) })
Check "temperatures: readings + missing = period, out of range <= readings" ($badTemp.Count -eq 0)

# Quality: both sections present.
$q = (Invoke-RestMethod -Uri "$base/reports/quality" -Headers $h).data
$names = @($q.PSObject.Properties.Name)
Check "quality: inspections and damaged_cases sections present" (($names -contains "inspections") -and ($names -contains "damaged_cases"))

# Date rules: bad dates, reversed range and periods over 366 days are refused.
$e1 = ErrorText { Invoke-RestMethod -Uri "$base/reports/entries?from=2026-02-30" -Headers $h }
Check "bad date 2026-02-30 refused" ($e1 -match "from must be")
$e2 = ErrorText { Invoke-RestMethod -Uri "$base/reports/entries?from=2026-05-10&to=2026-05-01" -Headers $h }
Check "from after to refused" ($e2 -match "on or before")
$e3 = ErrorText { Invoke-RestMethod -Uri "$base/reports/invoices?from=2020-01-01&to=2021-06-01" -Headers $h }
Check "period over 366 days refused" ($e3 -match "366")
$e4 = ErrorText { Invoke-RestMethod -Uri "$base/reports/exits?to=2026-1-1" -Headers $h }
Check "bad date format refused" ($e4 -match "to must be")

if ($script:failed -eq 0) { Write-Host "All checks passed" -ForegroundColor Green }
else { Write-Host "$($script:failed) check(s) failed" -ForegroundColor Red; exit 1 }
