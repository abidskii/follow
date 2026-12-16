-- Single-message jobs still reference the import directly. A batch belongs
-- to the mailbox so deleting one import won't delete the whole job.
ALTER TABLE background_jobs
  DROP CONSTRAINT background_jobs_check,
  DROP CONSTRAINT background_jobs_state_check,
  ADD COLUMN total integer CHECK (total > 0 AND processed <= total),
  ADD COLUMN paused boolean NOT NULL DEFAULT false,
  ADD COLUMN related integer NOT NULL DEFAULT 0,
  ADD COLUMN unrelated integer NOT NULL DEFAULT 0,
  ADD COLUMN uncertain integer NOT NULL DEFAULT 0,
  ADD COLUMN skipped integer NOT NULL DEFAULT 0,
  ADD CHECK (state IN ('queued','running','succeeded','failed','cancelled')),
  ADD CHECK ((kind='sync' AND total IS NULL AND message_id IS NULL)
          OR (kind='classify' AND (total IS NULL) <> (message_id IS NULL))),
  ADD CHECK (total IS NULL OR processed = related + unrelated + uncertain + skipped);

CREATE TABLE classification_batch_items (
  job_id bigint NOT NULL REFERENCES background_jobs ON DELETE CASCADE,
  position integer NOT NULL,
  mailbox text NOT NULL,
  message_id text NOT NULL,
  PRIMARY KEY (job_id,position),
  FOREIGN KEY (mailbox,message_id) REFERENCES gmail_messages ON DELETE CASCADE
);
CREATE INDEX batch_message ON classification_batch_items(mailbox,message_id);
