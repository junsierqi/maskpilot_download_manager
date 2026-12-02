-- Preserve legacy0/1 meanings; runtime backs up before this migration.
ALTER TABLE tasks RENAME COLUMN live_format TO live_format_legacy;
ALTER TABLE tasks ADD COLUMN live_format INTEGER NOT NULL DEFAULT 0 CHECK(live_format IN(0,1,2));
UPDATE tasks SET live_format=live_format_legacy;
ALTER TABLE tasks DROP COLUMN live_format_legacy;
PRAGMA user_version=24;
