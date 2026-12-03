# API contract v1

Status: **draft for the Qt developer (Member 3)**. Changes go through the backend lead (Member 1) and are
recorded here before either side depends on them.

Base URL: `http://<server-ip>:8081/api/v1` (port and host are configurable in the Qt client; never hard-code them).

## Conventions

- JSON only: `Content-Type: application/json`, UTF-8.
- Names are `snake_case`. Dates/times are ISO 8601 in **UTC** (`2026-11-27T06:16:03.603Z`); the client displays facility-local time.
- Weights are decimal kg and money is decimal; never floats in the database. (Later endpoints will send them as JSON numbers with up to 3 decimals.)
- **Authentication is enforced.** Every endpoint except `GET /health` and `POST /auth/login` requires the header `Authorization: Bearer <token>` (token from `/auth/login`, valid 8 hours). The Qt `ApiClient` adds it to every request and sends the user back to the login screen on `401`.
- Permissions are checked by the server. The login response lists the user's `permissions`; the client uses them only to show/hide buttons (never as security).

### Success envelope
```json
{ "success": true, "data": { }, "message": "Operation completed" }
```

### Error envelope
```json
{ "success": false,
  "error": { "code": "VALIDATION_ERROR", "message": "Invalid farmer data",
             "details": [ { "field": "code", "message": "is required" } ] } }
```

| HTTP | `error.code`       | When |
|------|--------------------|------|
| 400  | `BAD_REQUEST`      | Malformed JSON, invalid id or query parameter |
| 401  | `UNAUTHORIZED`     | Missing, invalid, expired or revoked token; wrong login |
| 403  | `FORBIDDEN`        | Logged in but lacking the required permission |
| 404  | `NOT_FOUND`        | Unknown endpoint or resource |
| 409  | `CONFLICT`         | Duplicate unique value (e.g. farmer `code`) |
| 422  | `VALIDATION_ERROR` | Field validation failed; see `error.details[]` |
| 500  | `INTERNAL_ERROR`   | Server problem; no internal details are exposed |

The client must show `error.message`, and highlight `details[].field` on forms. Validation is also done by the server even if the form validates first.

### Pagination (list endpoints)
Query: `page` (default 1), `page_size` (default 20, max 100). Response `data`:
```json
{ "items": [ ], "page": 1, "page_size": 20, "total": 57 }
```

## System

### GET /health
`200` -> `{ "success": true, "data": { "status": "ok", "service": "cold-storage-backend" }, "message": "Operation completed" }`

Use it for the "connection status" indicator on the login screen.

## Auth

### POST /auth/login
Body: `{ "username": "admin", "password": "..." }`

`200` ->
```json
{ "success": true, "message": "Login successful",
  "data": { "token": "<64 hex chars>", "token_type": "Bearer", "expires_at": "2026-11-27T14:00:00.000Z",
            "user": { "id": 1, "username": "admin", "full_name": "Administrator", "role": "Administrator",
                      "permissions": ["farmers.read", "farmers.write", "..."] } } }
```
Errors: `401 UNAUTHORIZED` "Invalid username or password" (same message for unknown user, wrong password, or deactivated account), `422` missing fields, `400` bad JSON.
Never store the password; keep the token in memory only.

### GET /auth/me
`200` -> `data` = the user object above plus `expires_at`. `401` if the token is missing, invalid, expired or revoked.

### POST /auth/logout
Revokes the current token. `200` -> `"Logged out"`. The client then discards the token.

### Permissions used so far
`farmers.read` (GET), `farmers.write` (POST, PUT). A user without it gets `403 FORBIDDEN`.

## Farmers

Farmers are never deleted once they exist: deactivate with `is_active: false`. (Farmers are updated with `PUT`, the full object; products and cold rooms with `PATCH`, partial.)

### Farmer object
| Field        | Type            | Notes |
|--------------|-----------------|-------|
| `id`         | integer         | Read-only |
| `code`       | string (<= 30)  | Required, unique |
| `full_name`  | string (<= 150) | Required |
| `phone`      | string or null  | <= 30 |
| `email`      | string or null  | <= 150, must contain `@` |
| `address`    | string or null  | <= 255 |
| `identifier` | string or null  | <= 50 (identity document number) |
| `notes`      | string or null  | <= 5000 |
| `is_active`  | boolean         | Default `true` |
| `created_at`, `updated_at` | string | Read-only, UTC |

Optional text fields: send `null`, omit them, or send `""`; the server stores `null`. Text is trimmed.

### GET /farmers
Query: `q` (search in name, code and phone), `is_active` (`true`/`false`), `page`, `page_size`. Sorted by name.
`200` -> paginated list (see above), `items` are farmer objects.

### POST /farmers
Body: farmer fields (`code` and `full_name` required).
`201` -> `data` = created farmer, `message` = "Farmer created". Errors: `409`, `422`, `400`.

Example:
```json
{ "code": "F001", "full_name": "Ahmed Ben Ali", "phone": "20123456" }
```

### GET /farmers/{id}
`200` -> farmer object. `404` if it does not exist, `400` if `{id}` is not a positive integer.

### PUT /farmers/{id}
Replaces all editable fields (send the full object, as the edit form holds all fields). Same validation as POST.
`200` -> updated farmer. Errors: `404`, `409`, `422`, `400`.

## Products

Permissions: `products.read` (GET), `products.write` (POST, PATCH). Products are deactivated (`is_active: false`), not deleted.

| Field | Type | Notes |
|-------|------|-------|
| `id` | integer | Read-only |
| `code` | string (<= 30) | Required, unique |
| `name` | string (<= 150) | Required |
| `min_temp_c`, `max_temp_c` | number | Required, -100..100, min <= max (degrees Celsius) |
| `min_humidity_pct`, `max_humidity_pct` | number or null | Optional but both or neither, 0..100, min <= max |
| `max_storage_days` | integer or null | 1..36500, maximum recommended storage duration |
| `is_active` | boolean | Default `true` |
| `created_at`, `updated_at` | string | Read-only, UTC |

- `GET /products`: query `q` (name or code), `is_active`, `page`, `page_size`. Paginated, sorted by name.
- `POST /products`: `201` with the created product. Errors `409` (duplicate code), `422`.
- `GET /products/{id}`: `200` or `404`.
- `PATCH /products/{id}`: **partial update**: send only the fields to change; the server validates the complete result. `200`, or `404`, `409`, `422`.

## Cold rooms

Permissions: `rooms.read` (GET), `rooms.write` (POST, PATCH, PUT compatibility).

| Field | Type | Notes |
|-------|------|-------|
| `id` | integer | Read-only |
| `code` | string (<= 30) | Required, unique |
| `name` | string (<= 150) | Required |
| `capacity_kg` | number | Required, > 0, up to 3 decimals |
| `min_temp_c`, `max_temp_c` | number | Required, min <= max |
| `min_humidity_pct`, `max_humidity_pct` | number or null | Same rule as products |
| `is_active` | boolean | Default `true` |
| `created_at`, `updated_at` | string | Read-only, UTC |

- `GET /cold-rooms`, `POST /cold-rooms`, `GET /cold-rooms/{id}`, `PATCH /cold-rooms/{id}`: same behaviour as products (sorted by code).
- `GET /cold-rooms/{id}/products` -> `{ "product_ids": [1, 2] }` (products that may be stored in the room).
- `PUT /cold-rooms/{id}/products` with `{ "product_ids": [1, 2] }` replaces the whole set. `422` if an id is not an existing product (nothing changes). An empty array clears it.
- Occupancy (`/cold-rooms/{id}/occupancy`) comes with the entries/stock milestone.

## Entries (receiving / bon d'entrée)

Permissions: `entries.write` (POST), `inventory.read` (GET).

One entry = one farmer + several product lines. Each line has a net weight (kg, up to 3 decimals) that is split
across one or more compatible cold rooms. The allocations of a line must add up exactly to `net_weight_kg`.
The whole entry is saved in one transaction: if any part fails, nothing is saved.

### POST /entries
```json
{ "farmer_id": 1, "notes": "optional",
  "lines": [
    { "product_id": 1, "net_weight_kg": 300.5,
      "allocations": [ { "room_id": 1, "quantity_kg": 200 }, { "room_id": 2, "quantity_kg": 100.5 } ] }
  ] }
```
`201` -> the entry: `id`, `reference` (`BE-2026-000001`), `entry_at` (UTC, set by the server, never sent by the client),
`farmer`, `status`, `notes`, `lines[]` with `allocations[]`.

Business errors are `422 VALIDATION_ERROR` with a message such as:
- `Farmer is inactive`, `Product #3 is not allowed in cold room #2`, `Cold room #2 has 50.000 kg free, 100.500 kg requested`.

Rules: a room may appear only once per line; the farmer, products and rooms must exist and be active; the room
capacity is checked against what is already stored, under a row lock.

### GET /entries (paginated, newest first) and GET /entries/{id}
`GET /entries/{id}` also returns `lines[]` with each product, its net weight and where it was stored (`allocations`).

## Transfers (moving stock between cold rooms)

Permission: `transfers.write`.

### POST /transfers
```json
{ "from_room_id": 1, "to_room_id": 2,
  "lines": [ { "lot_id": 5, "quantity_kg": 100.5 } ] }
```
Moves part or all of an existing lot from one room to another, in one transaction.
- The lot must be stored in `from_room_id` with at least that quantity.
- The destination room must be active, must allow the lot's product, and must have enough free capacity.
- `201` -> summary: `from_room_id`, `to_room_id`, `lines[]` with `lot_id`, `product_id`, `quantity_kg`.
- Business errors are `422 VALIDATION_ERROR`, e.g. `Lot #5 has 50.000 kg in cold room #1, 100.500 kg requested`.

Each move writes a `transfer_out` and a `transfer_in` row in the stock movement ledger.
The lot id is listed in `stock_lots` (no endpoint for it yet).

## Exits (goods leaving a cold room, with invoice and full payment)

Permission: `exits.write`. One exit = one farmer, one room. Full payment is required before release.

### POST /exits
```json
{ "room_id": 1, "farmer_id": 1,
  "lines": [ { "lot_id": 5, "quantity_kg": 50 } ],
  "payment": { "amount": 100, "method": "cash", "reference": "optional" } }
```
In one transaction: checks the stock and the farmer, computes the invoice, requires the payment to equal the total,
then writes the exit, the stock movements, the invoice, its lines and the payment.

Billing per line: `quantity_kg x rate_per_kg_per_day x billable_days`, rounded to the millime.
- `billable_days` = calendar days in Tunisia time (UTC+1), entry day and exit day both counted.
- The rate is the farmer's own rate for the product if it exists, otherwise the product default (see /billing/rates).

`201` -> `exit` (id, farmer_id, room_id) and `invoice` (id, total_amount, currency, lines[] with entry_date, exit_date,
billable_days, rate, amount; payment).

Business errors are `422 VALIDATION_ERROR`, e.g.:
- `Full payment of 100.000 TND is required before release (received 90.000)`
- `No billing rate set for product #3`
- `Lot #5 does not belong to farmer #1`

## Billing rates (price per kg per day)

Permission: `config.manage`. A rate belongs to a product. A farmer-specific rate overrides the product default for that farmer.

### PUT /billing/rates
```json
{ "product_id": 3, "farmer_id": null, "rate_per_kg_per_day": 2, "currency": "TND" }
```
- `farmer_id` is optional: leave it out (or `null`) for the product default; set it for a farmer discount.
- Adds a new rate, effective now. Old rates are kept, so past invoices keep the rate that applied on their day.
- `200` -> the new rate. `currency` is optional (default `TND`). Up to 3 decimals.
- `422` if the product or farmer does not exist.

### GET /billing/rates?product_id=3[&farmer_id=1]
Returns the rate in force now for that product (or that product and farmer). `404` if none is set.

## Not available yet (planned)
Users management, inventory views, transfers, exits, invoices.
Each will be added here before implementation.
