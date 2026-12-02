-- V004: receiving (entries), stock lots, room allocations and the append-only movement ledger.
-- Weights are DECIMAL(12,3) kg. entry_at is UTC; billing (later) uses the calendar days of entry_at.

CREATE TABLE entries (
    id          BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    reference   VARCHAR(30)     NULL,            -- set in the same transaction: BE-YYYY-NNNNNN
    farmer_id   BIGINT UNSIGNED NOT NULL,
    entry_at    DATETIME(3)     NOT NULL,
    status      ENUM('confirmed','cancelled') NOT NULL DEFAULT 'confirmed',
    notes       VARCHAR(500)    NULL,
    created_by  BIGINT UNSIGNED NOT NULL,
    created_at  DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    PRIMARY KEY (id),
    UNIQUE KEY uq_entries_reference (reference),
    KEY idx_entries_farmer_id (farmer_id),
    KEY idx_entries_entry_at (entry_at),
    CONSTRAINT fk_entries_farmer     FOREIGN KEY (farmer_id)  REFERENCES farmers (id),
    CONSTRAINT fk_entries_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE entry_details (
    id            BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    entry_id      BIGINT UNSIGNED NOT NULL,
    product_id    BIGINT UNSIGNED NOT NULL,
    net_weight_kg DECIMAL(12,3)   NOT NULL,
    PRIMARY KEY (id),
    KEY idx_entry_details_entry_id (entry_id),
    KEY idx_entry_details_product_id (product_id),
    CONSTRAINT chk_entry_details_weight CHECK (net_weight_kg > 0),
    CONSTRAINT fk_entry_details_entry   FOREIGN KEY (entry_id)   REFERENCES entries (id),
    CONSTRAINT fk_entry_details_product FOREIGN KEY (product_id) REFERENCES products (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

-- One lot per product line: keeps the farmer, product and ORIGINAL entry date.
CREATE TABLE stock_lots (
    id              BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    entry_detail_id BIGINT UNSIGNED NOT NULL,
    farmer_id       BIGINT UNSIGNED NOT NULL,
    product_id      BIGINT UNSIGNED NOT NULL,
    entry_at        DATETIME(3)     NOT NULL,
    received_kg     DECIMAL(12,3)   NOT NULL,
    remaining_kg    DECIMAL(12,3)   NOT NULL,
    PRIMARY KEY (id),
    UNIQUE KEY uq_stock_lots_detail (entry_detail_id),
    KEY idx_stock_lots_farmer_id (farmer_id),
    KEY idx_stock_lots_product_id (product_id),
    KEY idx_stock_lots_entry_at (entry_at),
    CONSTRAINT chk_stock_lots_remaining CHECK (remaining_kg >= 0 AND remaining_kg <= received_kg),
    CONSTRAINT fk_stock_lots_detail  FOREIGN KEY (entry_detail_id) REFERENCES entry_details (id),
    CONSTRAINT fk_stock_lots_farmer  FOREIGN KEY (farmer_id)       REFERENCES farmers (id),
    CONSTRAINT fk_stock_lots_product FOREIGN KEY (product_id)      REFERENCES products (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

-- How much of a lot sits in each room. Sum per room must never exceed room capacity (checked in code, under row locks).
CREATE TABLE stock_allocations (
    id           BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    lot_id       BIGINT UNSIGNED NOT NULL,
    room_id      BIGINT UNSIGNED NOT NULL,
    quantity_kg  DECIMAL(12,3)   NOT NULL,
    PRIMARY KEY (id),
    UNIQUE KEY uq_stock_allocations_lot_room (lot_id, room_id),
    KEY idx_stock_allocations_room_id (room_id),
    CONSTRAINT chk_stock_allocations_qty CHECK (quantity_kg > 0),
    CONSTRAINT fk_stock_allocations_lot  FOREIGN KEY (lot_id)  REFERENCES stock_lots (id),
    CONSTRAINT fk_stock_allocations_room FOREIGN KEY (room_id) REFERENCES cold_rooms (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

-- Append-only ledger: every confirmed quantity movement. Rows cannot be changed or deleted.
CREATE TABLE stock_movements (
    id            BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    movement_type ENUM('receive','transfer_out','transfer_in','exit','quarantine','adjustment') NOT NULL,
    lot_id        BIGINT UNSIGNED NOT NULL,
    room_id       BIGINT UNSIGNED NULL,
    quantity_kg   DECIMAL(12,3)   NOT NULL,
    entry_id      BIGINT UNSIGNED NULL,
    created_by    BIGINT UNSIGNED NOT NULL,
    created_at    DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    PRIMARY KEY (id),
    KEY idx_stock_movements_lot_id (lot_id),
    KEY idx_stock_movements_room_id (room_id),
    KEY idx_stock_movements_entry_id (entry_id),
    CONSTRAINT fk_stock_movements_lot        FOREIGN KEY (lot_id)     REFERENCES stock_lots (id),
    CONSTRAINT fk_stock_movements_room       FOREIGN KEY (room_id)    REFERENCES cold_rooms (id),
    CONSTRAINT fk_stock_movements_entry      FOREIGN KEY (entry_id)   REFERENCES entries (id),
    CONSTRAINT fk_stock_movements_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TRIGGER trg_stock_movements_no_update BEFORE UPDATE ON stock_movements FOR EACH ROW
    SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'stock_movements is append-only';
CREATE TRIGGER trg_stock_movements_no_delete BEFORE DELETE ON stock_movements FOR EACH ROW
    SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'stock_movements is append-only';
