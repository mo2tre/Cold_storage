-- V006: exits as documents, invoices (one per exit), invoice lines (one per lot) and payments.
-- Rules (plan sections 2.5 and 9): billable days = calendar days in local time, entry day and exit day both counted;
-- full payment is recorded in the same transaction as the exit (release only after payment).

CREATE TABLE exits (
    id          BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    farmer_id   BIGINT UNSIGNED NOT NULL,
    room_id     BIGINT UNSIGNED NOT NULL,
    created_by  BIGINT UNSIGNED NOT NULL,
    created_at  DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    PRIMARY KEY (id),
    KEY idx_exits_farmer_id (farmer_id),
    CONSTRAINT fk_exits_farmer     FOREIGN KEY (farmer_id)  REFERENCES farmers (id),
    CONSTRAINT fk_exits_room       FOREIGN KEY (room_id)    REFERENCES cold_rooms (id),
    CONSTRAINT fk_exits_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

-- Link each exit movement to its exit document.
ALTER TABLE stock_movements
    ADD COLUMN exit_id BIGINT UNSIGNED NULL AFTER entry_id,
    ADD KEY idx_stock_movements_exit_id (exit_id),
    ADD CONSTRAINT fk_stock_movements_exit FOREIGN KEY (exit_id) REFERENCES exits (id);

CREATE TABLE invoices (
    id           BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    exit_id      BIGINT UNSIGNED NOT NULL,
    farmer_id    BIGINT UNSIGNED NOT NULL,
    total_amount DECIMAL(12,3)   NOT NULL,
    currency     CHAR(3)         NOT NULL DEFAULT 'TND',
    status       ENUM('paid')    NOT NULL DEFAULT 'paid',
    created_by   BIGINT UNSIGNED NOT NULL,
    created_at   DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    PRIMARY KEY (id),
    UNIQUE KEY uq_invoices_exit (exit_id),
    KEY idx_invoices_farmer_id (farmer_id),
    CONSTRAINT chk_invoices_total CHECK (total_amount >= 0),
    CONSTRAINT fk_invoices_exit       FOREIGN KEY (exit_id)    REFERENCES exits (id),
    CONSTRAINT fk_invoices_farmer     FOREIGN KEY (farmer_id)  REFERENCES farmers (id),
    CONSTRAINT fk_invoices_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE invoice_lines (
    id                  BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    invoice_id          BIGINT UNSIGNED NOT NULL,
    lot_id              BIGINT UNSIGNED NOT NULL,
    product_id          BIGINT UNSIGNED NOT NULL,
    quantity_kg         DECIMAL(12,3)   NOT NULL,
    rate_per_kg_per_day DECIMAL(10,3)   NOT NULL,
    entry_date          DATE            NOT NULL,
    exit_date           DATE            NOT NULL,
    billable_days       INT UNSIGNED    NOT NULL,
    amount              DECIMAL(12,3)   NOT NULL,
    PRIMARY KEY (id),
    KEY idx_invoice_lines_invoice_id (invoice_id),
    CONSTRAINT chk_invoice_lines_days CHECK (billable_days > 0),
    CONSTRAINT fk_invoice_lines_invoice FOREIGN KEY (invoice_id) REFERENCES invoices (id),
    CONSTRAINT fk_invoice_lines_lot     FOREIGN KEY (lot_id)     REFERENCES stock_lots (id),
    CONSTRAINT fk_invoice_lines_product FOREIGN KEY (product_id) REFERENCES products (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;

CREATE TABLE payments (
    id          BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    invoice_id  BIGINT UNSIGNED NOT NULL,
    amount      DECIMAL(12,3)   NOT NULL,
    method      VARCHAR(30)     NOT NULL,
    reference   VARCHAR(60)     NULL,
    paid_at     DATETIME(3)     NOT NULL,
    created_by  BIGINT UNSIGNED NOT NULL,
    PRIMARY KEY (id),
    KEY idx_payments_invoice_id (invoice_id),
    CONSTRAINT chk_payments_amount CHECK (amount > 0),
    CONSTRAINT fk_payments_invoice    FOREIGN KEY (invoice_id) REFERENCES invoices (id),
    CONSTRAINT fk_payments_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;
