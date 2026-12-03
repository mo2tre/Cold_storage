# API v1 — Operations and quality (V007)

Base path: `/api/v1`. Same envelopes and error codes as `docs/api-contract-v1.md`.
Local day = UTC+1 (Tunisia), as in billing.

## Quarantine room
A room is a quarantine room when `cold_rooms.is_quarantine = 1`. There is no API for it yet:
`UPDATE cold_rooms SET is_quarantine = 1 WHERE id = <room id>;`
Damaged goods only move to a quarantine room, never to a working room.

## Temperatures
One manual reading per room per local day. Out-of-range is computed from the room limits when saved.

| Method | Path | Permission | Notes |
|---|---|---|---|
| POST | `/temperature-logs` | temperature.write | body `{room_id, temperature_c, note?}`; 409 if today's reading exists |
| GET | `/cold-rooms/{id}/temperature-logs?limit=30` | inventory.read | newest first, limit 1–365 |

## Inspections
Condition values: `bon_etat`, `a_surveiller`, `deterioration`, `pourriture`, `risque_perte`.
The lot must be stored in that room (422 otherwise).

| Method | Path | Permission | Notes |
|---|---|---|---|
| POST | `/inspections` | inspections.write | body `{room_id, lot_id, condition_code, note?}` |
| GET | `/cold-rooms/{id}/inspections?limit=30` | inventory.read | newest first |

## Storage alerts
| Method | Path | Permission | Notes |
|---|---|---|---|
| GET | `/cold-rooms/{id}/storage-alerts` | inventory.read | lots stored longer than `products.max_storage_days`, plus latest temperature |

## Damaged-stock cases
Opening a case moves the quantity from the source room to the quarantine room in one transaction and writes a
`quarantine` movement. Billing continues from the entry day until `spoiled_day` (inclusive), then stops.
One open case per lot per quarantine room.

| Method | Path | Permission | Notes |
|---|---|---|---|
| POST | `/damaged-stock-cases` | inspections.write | body `{source_room_id, quarantine_room_id, lot_id, quantity_kg, reason, spoiled_day}` (`spoiled_day` = YYYY-MM-DD) |
| GET | `/damaged-stock-cases?status=open\|all` | inventory.read | default `open` |
| GET | `/damaged-stock-cases/{id}` | inventory.read | 404 if unknown |
| POST | `/damaged-stock-cases/{id}/disposition` | exits.write | body `{decision, note?, payment: {amount, method, reference?}}` |

`decision`: `destruction`, `collection`, `return`, `other`.

Disposition is a normal exit of the whole case from the quarantine room: full payment required before release,
invoice and invoice line created, the case is closed in the same transaction. The response is the exit summary
(`exit`, `invoice`). Partial release of a case is not supported yet.

Refusals: 422 `VALIDATION_ERROR` with a readable message (e.g. "is not a quarantine room", "already closed",
"Full payment of X TND is required before release").

## Quarantine status and guard (V008)
| Method | Path | Permission | Notes |
|---|---|---|---|
| PUT | `/cold-rooms/{id}/quarantine` | rooms.write | body `{"is_quarantine": true\|false}`; refused while the room holds stock |

Stock enters a quarantine room only through a damaged-stock case. Transfers into it are refused with a clear message.
Entries and any other insert into `stock_allocations` are refused by a database trigger (the API returns an internal
error for entries until the entries repository gets the same check).
