ALTER TABLE tasks ADD COLUMN mirror_options TEXT NOT NULL DEFAULT '';
PRAGMA user_version=23;
