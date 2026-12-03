-- V007: operations and quality: quarantine rooms, daily temperatures, inspections, damaged-stock cases.
-- Rules (plan sections 10-11):
--   * one manual temperature reading per room per local day;
--   * damaged goods move to a dedicated quarantine room (is_quarantine = 1), never into a working room;
--   * damaged goods stay billable from the entry day until the spoiled day (inclusive), then stop accruing;
--   * the invoice is issued when the goods leave the quarantine room, with full payment (same as a normal exit);
--   * the case stays open until that exit is recorded.

-- Mark a room as quarantine (no API yet): UPDATE cold_rooms SET is_quarantine = 1 WHERE id = <room id>;
ALTER TABLE cold_rooms
    ADD COLUMN is_quarantine TINYINT(1) NOT NULL DEFAULT 0 AFTER is_active;

CREATE TABLE temperature_logs (
    id              BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    room_id         BIGINT UNSIGNED NOT NULL,
    reading_day     DATE            NOT NULL,            -- local (UTC+1) day of the reading
    temperature_c   DECIMAL(5,2)    NOT NULL,
    is_out_of_range TINYINT(1)      NOT NULL,            -- computed from the room limits at insert time
    note            VARCHAR(255)    NULL,
    created_by      BIGINT UNSIGNED NOT NULL,
    created_at      DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    PRIMARY KEY (id),
    UNIQUE KEY uq_temperature_logs_room_day (room_id, reading_day),
    CONSTRAINT fk_temperature_logs_room       FOREIGN KEY (room_id)    REFERENCES cold_rooms (id),
    CONSTRAINT fk_temperature_logs_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE inspections (
    id              BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    room_id         BIGINT UNSIGNED NOT NULL,
    lot_id          BIGINT UNSIGNED NOT NULL,
    condition_code  ENUM('bon_etat','a_surveiller','deterioration','pourriture','risque_perte') NOT NULL,
    note            VARCHAR(255)    NULL,
    inspected_day   DATE            NOT NULL,
    created_by      BIGINT UNSIGNED NOT NULL,
    created_at      DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    PRIMARY KEY (id),
    KEY idx_inspections_room_id (room_id),
    KEY idx_inspections_lot_id (lot_id),
    CONSTRAINT fk_inspections_room       FOREIGN KEY (room_id)    REFERENCES cold_rooms (id),
    CONSTRAINT fk_inspections_lot        FOREIGN KEY (lot_id)     REFERENCES stock_lots (id),
    CONSTRAINT fk_inspections_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE damaged_stock_cases (
    id                  BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    farmer_id           BIGINT UNSIGNED NOT NULL,
    product_id          BIGINT UNSIGNED NOT NULL,
    lot_id              BIGINT UNSIGNED NOT NULL,
    source_room_id      BIGINT UNSIGNED NOT NULL,
    quarantine_room_id  BIGINT UNSIGNED NOT NULL,
    quantity_kg         DECIMAL(12,3)   NOT NULL,
    reason              VARCHAR(255)    NOT NULL,
    spoiled_day         DATE            NOT NULL,        -- last billable day (local)
    status              ENUM('open','closed') NOT NULL DEFAULT 'open',
    decision            ENUM('destruction','collection','return','other') NULL,
    decision_note       VARCHAR(255)    NULL,
    exit_id             BIGINT UNSIGNED NULL,
    created_by          BIGINT UNSIGNED NOT NULL,
    created_at          DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    closed_by           BIGINT UNSIGNED NULL,
    closed_at           DATETIME(3)     NULL,
    PRIMARY KEY (id),
    KEY idx_damaged_cases_lot_room (lot_id, quarantine_room_id, status),
    KEY idx_damaged_cases_status (status),
    CONSTRAINT chk_damaged_cases_qty CHECK (quantity_kg > 0),
    CONSTRAINT fk_damaged_cases_farmer      FOREIGN KEY (farmer_id)          REFERENCES farmers (id),
    CONSTRAINT fk_damaged_cases_product     FOREIGN KEY (product_id)         REFERENCES products (id),
    CONSTRAINT fk_damaged_cases_lot         FOREIGN KEY (lot_id)             REFERENCES stock_lots (id),
    CONSTRAINT fk_damaged_cases_source      FOREIGN KEY (source_room_id)     REFERENCES cold_rooms (id),
    CONSTRAINT fk_damaged_cases_quarantine  FOREIGN KEY (quarantine_room_id) REFERENCES cold_rooms (id),
    CONSTRAINT fk_damaged_cases_exit        FOREIGN KEY (exit_id)            REFERENCES exits (id),
    CONSTRAINT fk_damaged_cases_created_by  FOREIGN KEY (created_by)         REFERENCES users (id),
    CONSTRAINT fk_damaged_cases_closed_by   FOREIGN KEY (closed_by)          REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;
