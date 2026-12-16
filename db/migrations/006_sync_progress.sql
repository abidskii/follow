ALTER TABLE background_jobs
    ADD COLUMN queued_at timestamptz,
    ADD COLUMN processed integer NOT NULL DEFAULT 0 CHECK (processed >= 0),
    ADD COLUMN imported integer NOT NULL DEFAULT 0 CHECK (imported BETWEEN 0 AND processed);

-- Completed jobs from before this migration have no measured progress.
UPDATE background_jobs SET queued_at = now() WHERE state IN ('queued', 'running');
ALTER TABLE background_jobs ALTER COLUMN queued_at SET DEFAULT now();
