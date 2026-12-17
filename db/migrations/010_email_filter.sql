ALTER TABLE ai_settings ADD COLUMN filter_mode text NOT NULL DEFAULT 'balanced'
  CHECK (filter_mode IN ('off','balanced','strict'));

-- Filtered messages are a subset of skipped items, separate from model results.
ALTER TABLE background_jobs
  ADD COLUMN filtered integer NOT NULL DEFAULT 0 CHECK (filtered BETWEEN 0 AND skipped),
  ADD COLUMN recover_filtered boolean NOT NULL DEFAULT false CHECK (NOT recover_filtered OR message_id IS NOT NULL);

CREATE TABLE filtered_emails (
  mailbox text NOT NULL,
  message_id text NOT NULL,
  reason text NOT NULL,
  PRIMARY KEY (mailbox,message_id),
  FOREIGN KEY (mailbox,message_id) REFERENCES gmail_messages ON DELETE CASCADE
);
