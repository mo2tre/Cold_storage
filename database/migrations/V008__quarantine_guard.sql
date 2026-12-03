-- V008: a quarantine room accepts stock only through a damaged-stock case.
-- The app checks this in transfers and gives a clear message. This trigger is the safety net for every other
-- path (entries, direct SQL). openCase sets @allow_quarantine_intake = 1 for its own transaction only.

DELIMITER //
CREATE TRIGGER trg_stock_allocations_quarantine_guard
BEFORE INSERT ON stock_allocations
FOR EACH ROW
BEGIN
    IF EXISTS (SELECT 1 FROM cold_rooms WHERE id = NEW.room_id AND is_quarantine = 1)
       AND COALESCE(@allow_quarantine_intake, 0) <> 1 THEN
        SIGNAL SQLSTATE '45000'
            SET MESSAGE_TEXT = 'Quarantine room: stock enters only through a damaged-stock case';
    END IF;
END//
DELIMITER ;
