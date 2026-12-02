-- V005: billing rate history, per product with optional per-farmer override.
-- farmer_id NULL = default rate of the product. A farmer row overrides the product default for that farmer.
-- A change is a NEW row with a new effective_from; old rows are never edited, so past invoices keep their rate.

CREATE TABLE billing_rates (
    id                  BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    product_id          BIGINT UNSIGNED NOT NULL,
    farmer_id           BIGINT UNSIGNED NULL,
    rate_per_kg_per_day DECIMAL(10,3)   NOT NULL,
    currency            CHAR(3)         NOT NULL DEFAULT 'TND',
    effective_from      DATETIME(3)     NOT NULL,
    created_by          BIGINT UNSIGNED NOT NULL,
    created_at          DATETIME(3)     NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    PRIMARY KEY (id),
    KEY idx_billing_rates_lookup (product_id, farmer_id, effective_from),
    CONSTRAINT chk_billing_rates_rate CHECK (rate_per_kg_per_day > 0),
    CONSTRAINT fk_billing_rates_product FOREIGN KEY (product_id) REFERENCES products (id),
    CONSTRAINT fk_billing_rates_farmer FOREIGN KEY (farmer_id) REFERENCES farmers (id),
    CONSTRAINT fk_billing_rates_created_by FOREIGN KEY (created_by) REFERENCES users (id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci;
