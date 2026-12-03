# Operations test: temperatures, inspections, storage alerts, damaged-stock case -> quarantine -> disposition with invoice.
# Needs the server running on http://localhost:8081, 1 active farmer, 1 active product, 1 active source room,
# and ONE quarantine room. Mark it once in the database first:
#   UPDATE cold_rooms SET is_quarantine = 1 WHERE id = <room id>;
# Then run:  .\tests\ops_test.ps1 -QuarantineRoomId <room id>
param([Parameter(Mandatory = $true)][int]$QuarantineRoomId)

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
$src = (Invoke-RestMethod -Uri "$base/cold-rooms?page_size=100" -Headers $h).data.items |
    Where-Object { $_.is_active -and -not $_.is_quarantine -and $_.id -ne $QuarantineRoomId } | Select-Object -First 1
if (-not $farmer -or -not $product -or -not $src)
{
    Write-Host "Need 1 active farmer, 1 active product, 1 active source room (other than the quarantine room)." -ForegroundColor Red
    exit 1
}
$a = $src.id
$q = $QuarantineRoomId
$p = $product.id
$f = $farmer.id
$today = (Get-Date).ToUniversalTime().AddHours(1).ToString("yyyy-MM-dd")

# Setup: product linked to the source room, default rate 2 TND, 20 kg received in the source room.
Invoke-RestMethod -Method Put -Uri "$base/cold-rooms/$a/products" -Headers $h -ContentType "application/json" `
    -Body ('{"product_ids":[' + $p + ']}') | Out-Null
Invoke-RestMethod -Method Put -Uri "$base/billing/rates" -Headers $h -ContentType "application/json" `
    -Body (@{ product_id = $p; rate_per_kg_per_day = 2; currency = "TND" } | ConvertTo-Json) | Out-Null
$entryBody = @{ farmer_id = $f; lines = @(@{ product_id = $p; net_weight_kg = 20;
    allocations = @(@{ room_id = $a; quantity_kg = 20 }) }) } | ConvertTo-Json -Depth 6
$entry = (Invoke-RestMethod -Method Post -Uri "$base/entries" -Headers $h -ContentType "application/json" -Body $entryBody).data
$lot = $entry.lines[0].lot_id
Check "setup: 20 kg received in source room" ($null -ne $lot)

# 1) Temperature: one reading per room per day.
$t1 = (Invoke-RestMethod -Method Post -Uri "$base/temperature-logs" -Headers $h -ContentType "application/json" `
    -Body (@{ room_id = $a; temperature_c = 4.5; note = "morning" } | ConvertTo-Json)).data
Check "temperature recorded" ($t1.temperature_c -eq 4.5)
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/temperature-logs" -Headers $h -ContentType "application/json" `
    -Body (@{ room_id = $a; temperature_c = 4.0 } | ConvertTo-Json) }
Check "second reading the same day: refused" ($err -like "*already exists*")
$logs = (Invoke-RestMethod -Uri "$base/cold-rooms/$a/temperature-logs" -Headers $h).data.items
Check "temperature history lists today's reading" (@($logs).Count -ge 1)

# 2) Inspections: lot must be in the room.
$insp = (Invoke-RestMethod -Method Post -Uri "$base/inspections" -Headers $h -ContentType "application/json" `
    -Body (@{ room_id = $a; lot_id = $lot; condition_code = "bon_etat"; note = "ok" } | ConvertTo-Json)).data
Check "inspection recorded (bon_etat)" ($insp.condition_code -eq "bon_etat")
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/inspections" -Headers $h -ContentType "application/json" `
    -Body (@{ room_id = $q; lot_id = $lot; condition_code = "pourriture" } | ConvertTo-Json) }
Check "inspection of a lot not in that room: refused" ($err -like "*not stored*")
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/inspections" -Headers $h -ContentType "application/json" `
    -Body (@{ room_id = $a; lot_id = $lot; condition_code = "unknown" } | ConvertTo-Json) }
Check "unknown condition code: refused" ($err -like "*must be one of*")

# 3) Storage alerts endpoint answers.
$alerts = (Invoke-RestMethod -Uri "$base/cold-rooms/$a/storage-alerts" -Headers $h).data
Check "storage alerts endpoint answers" ($null -ne $alerts.storage_alerts)

# 4) Damaged-stock case: 5 kg moved from the source room to the quarantine room.
$case = (Invoke-RestMethod -Method Post -Uri "$base/damaged-stock-cases" -Headers $h -ContentType "application/json" `
    -Body (@{ source_room_id = $a; quarantine_room_id = $q; lot_id = $lot; quantity_kg = 5;
              reason = "pourriture visible"; spoiled_day = $today } | ConvertTo-Json)).data
Check "case opened, status open" ($case.status -eq "open")

$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/damaged-stock-cases" -Headers $h -ContentType "application/json" `
    -Body (@{ source_room_id = $a; quarantine_room_id = $a; lot_id = $lot; quantity_kg = 1;
              reason = "x"; spoiled_day = $today } | ConvertTo-Json) }
Check "quarantine room must differ from source: refused" ($err -like "*must be different*")
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/damaged-stock-cases" -Headers $h -ContentType "application/json" `
    -Body (@{ source_room_id = $q; quarantine_room_id = $a; lot_id = $lot; quantity_kg = 1;
              reason = "x"; spoiled_day = $today } | ConvertTo-Json) }
Check "destination that is not quarantine: refused" ($err -like "*not a quarantine room*")
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/damaged-stock-cases" -Headers $h -ContentType "application/json" `
    -Body (@{ source_room_id = $a; quarantine_room_id = $q; lot_id = $lot; quantity_kg = 1;
              reason = "x"; spoiled_day = $today } | ConvertTo-Json) }
Check "second open case for the same lot: refused" ($err -like "*already has an open*")

# 4b) Quarantine guard: transfers and entries cannot put stock into the quarantine room.
$trQ = @{ from_room_id = $a; to_room_id = $q; lines = @(@{ lot_id = $lot; quantity_kg = 1 }) } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/transfers" -Headers $h -ContentType "application/json" -Body $trQ }
Check "transfer into quarantine room: refused" ($err -like "*is a quarantine room*")

# Link the product to the quarantine room so the entry is refused by the database guard, not by the product check.
Invoke-RestMethod -Method Put -Uri "$base/cold-rooms/$q/products" -Headers $h -ContentType "application/json" `
    -Body ('{"product_ids":[' + $p + ']}') | Out-Null
$entryQ = @{ farmer_id = $f; lines = @(@{ product_id = $p; net_weight_kg = 1;
    allocations = @(@{ room_id = $q; quantity_kg = 1 }) }) } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/entries" -Headers $h -ContentType "application/json" -Body $entryQ }
Check "entry into quarantine room: refused" ($err -like "*is a quarantine room*")

# 4c) A room that holds stock cannot change its quarantine status.
$err = ErrorText { Invoke-RestMethod -Method Put -Uri "$base/cold-rooms/$q/quarantine" -Headers $h -ContentType "application/json" -Body '{"is_quarantine":false}' }
Check "quarantine status change on a room with stock: refused" ($err -like "*still holds stock*")

# 5) Quarantined goods cannot be exited from the source room (only 15 kg left there).
$tooMuch = @{ room_id = $a; farmer_id = $f; lines = @(@{ lot_id = $lot; quantity_kg = 16 });
    payment = @{ amount = 32; method = "cash" } } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/exits" -Headers $h -ContentType "application/json" -Body $tooMuch }
Check "source room cannot release the quarantined 5 kg" ($err -like "*requested*")

# 6) Disposition: full release of the case with full payment (one billable day: entered and spoiled today).
$rate = (Invoke-RestMethod -Uri "$base/billing/rates?product_id=$p&farmer_id=$f" -Headers $h).data.rate_per_kg_per_day
$expected = [math]::Round(5 * [double]$rate * 1, 3)

$noPay = @{ decision = "destruction"; note = "detruit" } | ConvertTo-Json -Depth 6
$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/damaged-stock-cases/$($case.id)/disposition" -Headers $h `
    -ContentType "application/json" -Body $noPay }
Check "disposition without payment: refused" ($err -like "*payment*")

$disp = @{ decision = "destruction"; note = "detruit devant le fermier";
    payment = @{ amount = $expected; method = "cash"; reference = "TEST-OPS" } } | ConvertTo-Json -Depth 6
$res = (Invoke-RestMethod -Method Post -Uri "$base/damaged-stock-cases/$($case.id)/disposition" -Headers $h `
    -ContentType "application/json" -Body $disp).data
Check "disposition: invoice total = 5 kg x rate x 1 day" ([double]$res.invoice.total_amount -eq $expected)
Check "disposition: invoice line billed to spoiled day" ([int]$res.invoice.lines[0].billable_days -eq 1)

$closed = (Invoke-RestMethod -Uri "$base/damaged-stock-cases/$($case.id)" -Headers $h).data
Check "case closed with decision" ($closed.status -eq "closed" -and $closed.decision -eq "destruction")

$err = ErrorText { Invoke-RestMethod -Method Post -Uri "$base/damaged-stock-cases/$($case.id)/disposition" -Headers $h `
    -ContentType "application/json" -Body $disp }
Check "closed case cannot be released twice" ($err -like "*already closed*")

Write-Host ""
if ($script:failed -eq 0) { Write-Host "All checks passed." -ForegroundColor Green }
else { Write-Host "$($script:failed) check(s) failed." -ForegroundColor Red; exit 1 }
