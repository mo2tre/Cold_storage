# Stock flow test: receiving -> transfer -> exit, plus the expected refusals.
# Needs the server running on http://localhost:8081 and 1 active farmer, 1 active product, 2 active cold rooms.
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
$rooms   = @((Invoke-RestMethod -Uri "$base/cold-rooms?page_size=100" -Headers $h).data.items | Where-Object { $_.is_active } | Select-Object -First 2)
if (-not $farmer -or -not $product -or $rooms.Count -lt 2)
{
    Write-Host "Need 1 active farmer, 1 active product and 2 active cold rooms." -ForegroundColor Red
    exit 1
}
$a = $rooms[0].id
$b = $rooms[1].id
$p = $product.id

# Link the product to both rooms (PUT replaces the list).
foreach ($r in @($a, $b))
{
    Invoke-RestMethod -Method Put -Uri "$base/cold-rooms/$r/products" -Headers $h -ContentType "application/json" `
        -Body ('{"product_ids":[' + $p + ']}') | Out-Null
}

# 1) Receiving 100 kg into room A.
$entryBody = @{ farmer_id = $farmer.id; lines = @(@{ product_id = $p; net_weight_kg = 100;
    allocations = @(@{ room_id = $a; quantity_kg = 100 }) }) } | ConvertTo-Json -Depth 6
$entry = (Invoke-RestMethod -Method Post -Uri "$base/entries" -Headers $h -ContentType "application/json" -Body $entryBody).data
Check "receive 100 kg: reference created" ($entry.reference -like "BE-*")
$lot = $entry.lines[0].lot_id
Check "receive 100 kg: line has lot_id" ($null -ne $lot)

# 2) Receiving more than the room can take is refused.
$bigBody = @{ farmer_id = $farmer.id; lines = @(@{ product_id = $p; net_weight_kg = 999999;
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

# 5) Exit 30 kg from room B.
$exBody = @{ room_id = $b; lines = @(@{ lot_id = $lot; quantity_kg = 30 }) } | ConvertTo-Json -Depth 6
$ex = Invoke-RestMethod -Method Post -Uri "$base/exits" -Headers $h -ContentType "application/json" -Body $exBody
Check "exit 30 kg from B" ($ex.success -eq $true)

# 6) Exit more than room B holds is refused.
$exBig = @{ room_id = $b; lines = @(@{ lot_id = $lot; quantity_kg = 999 }) } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/exits" -Headers $h -ContentType "application/json" -Body $exBig }
Check "exit too much: refused" ($err -like "*requested*")

# 7) Expected stock now: A = 60 kg, B = 10 kg.
$det = (Invoke-RestMethod -Uri "$base/entries/$($entry.id)" -Headers $h).data
$alloc = $det.lines[0].allocations
$qA = ($alloc | Where-Object { $_.room_id -eq $a }).quantity_kg
$qB = ($alloc | Where-Object { $_.room_id -eq $b }).quantity_kg
Check "stock after moves: room A = 60 kg" ($qA -eq 60)
Check "stock after moves: room B = 10 kg" ($qB -eq 10)

Write-Host ""
if ($script:failed -eq 0) { Write-Host "All checks passed." -ForegroundColor Green }
else { Write-Host "$($script:failed) check(s) failed." -ForegroundColor Red; exit 1 }
