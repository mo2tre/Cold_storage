# Stock flow test: receiving -> transfer -> exit with invoice and full payment, plus the expected refusals.
# Needs the server running on http://localhost:8081 and 1 active farmer, 1 active product, 2 active cold rooms.
# Assumes the test runs on one day (entry and exit on the same day = 1 billable day).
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

$secure = Read-Host "Password for admin" -AsSecureString
$pw = [System.Net.NetworkCredential]::new("", $secure).Password
$login = Invoke-RestMethod -Method Post -Uri "$base/auth/login" -ContentType "application/json" `
    -Body (@{ username = "admin"; password = $pw } | ConvertTo-Json)
$h = @{ Authorization = "Bearer $($login.data.token)" }
Check "login" ($null -ne $login.data.token)

$farmer  = (Invoke-RestMethod -Uri "$base/farmers?page_size=100" -Headers $h).data.items | Where-Object { $_.is_active } | Select-Object -First 1
$product = (Invoke-RestMethod -Uri "$base/products?page_size=100" -Headers $h).data.items | Where-Object { $_.is_active } | Select-Object -First 1
$rooms   = @((Invoke-RestMethod -Uri "$base/cold-rooms?page_size=100" -Headers $h).data.items | Where-Object { $_.is_active -and -not $_.is_quarantine } | Select-Object -First 2)
if (-not $farmer -or -not $product -or $rooms.Count -lt 2)
{
    Write-Host "Need 1 active farmer, 1 active product and 2 active cold rooms." -ForegroundColor Red
    exit 1
}
$a = $rooms[0].id
$b = $rooms[1].id
$p = $product.id
$f = $farmer.id

# Link the product to both rooms (PUT replaces the list).
foreach ($r in @($a, $b))
{
    Invoke-RestMethod -Method Put -Uri "$base/cold-rooms/$r/products" -Headers $h -ContentType "application/json" `
        -Body ('{"product_ids":[' + $p + ']}') | Out-Null
}

# Make sure the product has a default rate (2 TND per kg per day).
Invoke-RestMethod -Method Put -Uri "$base/billing/rates" -Headers $h -ContentType "application/json" `
    -Body (@{ product_id = $p; rate_per_kg_per_day = 2; currency = "TND" } | ConvertTo-Json) | Out-Null

# 1) Receiving 100 kg into room A.
$entryBody = @{ farmer_id = $f; lines = @(@{ product_id = $p; net_weight_kg = 100;
    allocations = @(@{ room_id = $a; quantity_kg = 100 }) }) } | ConvertTo-Json -Depth 6
$entry = (Invoke-RestMethod -Method Post -Uri "$base/entries" -Headers $h -ContentType "application/json" -Body $entryBody).data
Check "receive 100 kg: reference created" ($entry.reference -like "BE-*")
$lot = $entry.lines[0].lot_id
Check "receive 100 kg: line has lot_id" ($null -ne $lot)

# 2) Receiving more than the room can take is refused.
$bigBody = @{ farmer_id = $f; lines = @(@{ product_id = $p; net_weight_kg = 999999;
    allocations = @(@{ room_id = $a; quantity_kg = 999999 }) }) } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/entries" -Headers $h -ContentType "application/json" -Body $bigBody }
Check "receive over capacity: refused" ($err -like "*kg free*")

# 3) Transfer 40 kg from A to B.
$trBody = @{ from_room_id = $a; to_room_id = $b; lines = @(@{ lot_id = $lot; quantity_kg = 40 }) } | ConvertTo-Json -Depth 6
$tr = Invoke-RestMethod -Method Post -Uri "$base/transfers" -Headers $h -ContentType "application/json" -Body $trBody
Check "transfer 40 kg A -> B" ($tr.success -eq $true)

# 4) Transfer more than room A holds is refused.
$trBig = @{ from_room_id = $a; to_room_id = $b; lines = @(@{ lot_id = $lot; quantity_kg = 999 }) } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/transfers" -Headers $h -ContentType "application/json" -Body $trBig }
Check "transfer too much: refused" ($err -like "*requested*")

# Expected invoice for 30 kg from B: the farmer's own rate if set, otherwise the product default.
try { $rate = (Invoke-RestMethod -Uri "$base/billing/rates?product_id=$p&farmer_id=$f" -Headers $h).data.rate_per_kg_per_day }
catch { $rate = (Invoke-RestMethod -Uri "$base/billing/rates?product_id=$p" -Headers $h).data.rate_per_kg_per_day }
$expected = [math]::Round(30 * [double]$rate * 1, 3)

$lines30 = @(@{ lot_id = $lot; quantity_kg = 30 })

# 5) Exit without payment is refused (release only after full payment).
$noPay = @{ room_id = $b; farmer_id = $f; lines = $lines30 } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/exits" -Headers $h -ContentType "application/json" -Body $noPay }
Check "exit without payment: refused" ($err -like "*before release*")

# 6) Exit with a wrong amount is refused.
$wrong = @{ room_id = $b; farmer_id = $f; lines = $lines30;
    payment = @{ amount = ($expected + 1); method = "cash" } } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/exits" -Headers $h -ContentType "application/json" -Body $wrong }
Check "exit with wrong amount: refused" ($err -like "*before release*")

# 7) Exit 30 kg from room B with the full payment: invoice is created.
$good = @{ room_id = $b; farmer_id = $f; lines = $lines30;
    payment = @{ amount = $expected; method = "cash"; reference = "TEST-FLOW" } } | ConvertTo-Json -Depth 6
$ex = Invoke-RestMethod -Method Post -Uri "$base/exits" -Headers $h -ContentType "application/json" -Body $good
Check "exit 30 kg from B with full payment" ($ex.success -eq $true)
Check "invoice total = 30 kg x rate x 1 day" ([double]$ex.data.invoice.total_amount -eq $expected)
Check "invoice has one line for the lot" ($ex.data.invoice.lines.Count -eq 1)

# 8) Exit more than room B holds is refused (even with a payment).
$exBig = @{ room_id = $b; farmer_id = $f; lines = @(@{ lot_id = $lot; quantity_kg = 999 });
    payment = @{ amount = 1; method = "cash" } } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/exits" -Headers $h -ContentType "application/json" -Body $exBig }
Check "exit too much: refused" ($err -like "*requested*")

# 9) Expected stock now: A = 60 kg, B = 10 kg.
$det = (Invoke-RestMethod -Uri "$base/entries/$($entry.id)" -Headers $h).data
$alloc = $det.lines[0].allocations
$qA = ($alloc | Where-Object { $_.room_id -eq $a }).quantity_kg
$qB = ($alloc | Where-Object { $_.room_id -eq $b }).quantity_kg
Check "stock after moves: room A = 60 kg" ($qA -eq 60)
Check "stock after moves: room B = 10 kg" ($qB -eq 10)

Write-Host ""
if ($script:failed -eq 0) { Write-Host "All checks passed." -ForegroundColor Green }
else { Write-Host "$($script:failed) check(s) failed." -ForegroundColor Red; exit 1 }
