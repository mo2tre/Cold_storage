$base = "http://localhost:8081/api/v1"
$pwd  = Read-Host "Password for admin" -AsSecureString
$pw   = [System.Net.NetworkCredential]::new("", $pwd).Password

# login (copy the exact body from smoke_test.ps1 if it differs)
$login = Invoke-RestMethod -Method Post -Uri "$base/auth/login" -ContentType "application/json" `
  -Body (@{ username = "admin"; password = $pw } | ConvertTo-Json)
$h = @{ Authorization = "Bearer $($login.data.token)" }

# pick the first farmer, product and room
$farmer  = (Invoke-RestMethod -Uri "$base/farmers?page_size=1" -Headers $h).data.items[0]
$product = (Invoke-RestMethod -Uri "$base/products?page_size=1" -Headers $h).data.items[0]
$room    = (Invoke-RestMethod -Uri "$base/cold-rooms?page_size=1" -Headers $h).data.items[0]

# link product to room
Invoke-RestMethod -Method Put -Uri "$base/cold-rooms/$($room.id)/products" -Headers $h `
  -ContentType "application/json" -Body (@{ product_ids = @($product.id) } | ConvertTo-Json)

# 1) valid entry: 300.5 kg into the room -> expect 201 + reference BE-2026-...
$ok = @{ farmer_id = $farmer.id; lines = @(@{ product_id = $product.id; net_weight_kg = 300.5;
        allocations = @(@{ room_id = $room.id; quantity_kg = 300.5 }) }) } | ConvertTo-Json -Depth 6
Invoke-RestMethod -Method Post -Uri "$base/entries" -Headers $h -ContentType "application/json" -Body $ok

# 2) too much for the room -> expect 422 with "kg free"
$big = @{ farmer_id = $farmer.id; lines = @(@{ product_id = $product.id; net_weight_kg = 999999;
        allocations = @(@{ room_id = $room.id; quantity_kg = 999999 }) }) } | ConvertTo-Json -Depth 6
try { Invoke-RestMethod -Method Post -Uri "$base/entries" -Headers $h -ContentType "application/json" -Body $big }
catch { $_.ErrorDetails.Message }