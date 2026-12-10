CREATE TABLE background_jobs (
  id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  kind text NOT NULL CHECK (kind IN ('sync','classify')),
  mailbox text NOT NULL REFERENCES gmail_connection(mailbox) ON DELETE CASCADE,
  message_id text,
  FOREIGN KEY (mailbox,message_id) REFERENCES gmail_messages ON DELETE CASCADE,
  CHECK ((kind='classify') = (message_id IS NOT NULL)),
  state text NOT NULL DEFAULT 'queued' CHECK (state IN ('queued','running','succeeded','failed')),
  attempts integer NOT NULL DEFAULT 0,
  generation bigint NOT NULL DEFAULT 0,
  available_at timestamptz NOT NULL DEFAULT now(),
  lease_until timestamptz,
  detail text NOT NULL DEFAULT ''
);
CREATE UNIQUE INDEX background_job_active ON background_jobs(kind) WHERE state IN ('queued','running');
CREATE INDEX background_job_ready ON background_jobs(available_at,id) WHERE state='queued';
