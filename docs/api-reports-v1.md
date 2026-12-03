# API v1 — Reports (read-only)

Base path: `/api/v1/reports`. Same envelopes and error codes as `docs/api-contract-v1.md`.
Every route is `GET` and needs the `reports.read` permission (Administrator and Manager).
Local day = UTC+1 (Tunisia), as in billing. Money is TND with 3 decimals (millimes), kg with 3 decimals, both as text.

## Periods
Period reports take `from` and `to` as `YYYY-MM-DD` local days, both ends inclusive.
- Default when omitted: the last 30 days, including today.
- `from` must be on or before `to`; the period may not exceed 366 days.
- Invalid dates or ranges return 400 with a clear message.
- Every period report echoes the period used in `data.period` (`from`, `to`, `days`).

## Current-state reports (no period)

| Method | Path | Returns |
|---|---|---|
| GET | `/reports/occupancy` | per active room: `capacity_kg`, `used_kg`, `free_kg`, `occupancy_pct`, `is_quarantine`; totals `total_capacity_kg`, `total_used_kg` |
| GET | `/reports/stock` | per product: `kg` in all rooms; total `total_kg` |

## Period reports

| Method | Path | Returns |
|---|---|---|
| GET | `/reports/entries?from&to` | confirmed entries of the period: `count`, `total_kg`, `items` (reference, day, farmer, kg) |
| GET | `/reports/exits?from&to` | releases of the period: `count`, `invoiced_total`, `items` (day, farmer, room, invoice id, total) |
| GET | `/reports/invoices?from&to` | invoices of the period: `total_amount`, `paid`, `balance`, `items` (exit id, farmer, total, paid, balance) |
| GET | `/reports/temperatures?from&to` | per active room: `readings`, `missing_days`, `out_of_range` over the period |
| GET | `/reports/quality?from&to` | `inspections` counted by condition code; `damaged_cases` counted and summed by status |

## Notes
- Invoices are grouped by their creation day; exits by their release day; entries by their entry day.
- `balance` = `total_amount` − `paid` (payments are summed per invoice).
- Quality counts inspections by `inspected_day` and damaged-stock cases by `created_at`.
- Reports never change data.

## Example

```
GET /api/v1/reports/invoices?from=2026-11-01&to=2026-11-30
```
```json
{
  "success": true,
  "data": {
    "period": { "from": "2026-11-01", "to": "2026-11-30", "days": 30 },
    "count": 1,
    "total_amount": "45.000",
    "paid": "45.000",
    "balance": "0.000",
    "items": [
      { "id": 1, "exit_id": 1, "day": "2026-11-12", "farmer": "…", "currency": "TND",
        "total_amount": "45.000", "paid": "45.000", "balance": "0.000" }
    ]
  },
  "message": "OK"
}
```
