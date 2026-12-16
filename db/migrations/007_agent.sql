-- Keep the original numeric identity after tracker deletion so an uncertain
-- or confirmed submission cannot be replayed by deleting and reimporting.
CREATE TABLE agent_journal (
    ticket uuid PRIMARY KEY DEFAULT gen_random_uuid(),
    application_id bigint NOT NULL,
    application_version integer NOT NULL CHECK (application_version > 0),
    job_url text NOT NULL CHECK (length(job_url) BETWEEN 1 AND 2048),
    destination text NOT NULL CHECK (length(destination) BETWEEN 1 AND 2048),
    state text NOT NULL CHECK (state IN ('discovered','prepared','uncertain','submitted','not_sent')),
    fingerprint text,
    created_at timestamptz NOT NULL DEFAULT now(),
    authorized_at timestamptz,
    resolved_at timestamptz,
    resolution text CHECK (resolution IN ('receipt','operator')),
    CHECK ((state = 'discovered') = (fingerprint IS NULL)),
    CHECK ((state IN ('uncertain','submitted','not_sent')) = (authorized_at IS NOT NULL)),
    CHECK ((state IN ('submitted','not_sent')) = (resolved_at IS NOT NULL)),
    CHECK ((resolved_at IS NULL) = (resolution IS NULL))
);
CREATE UNIQUE INDEX agent_submission_url ON agent_journal(job_url)
    WHERE state IN ('uncertain','submitted');
CREATE UNIQUE INDEX agent_submission_record ON agent_journal(application_id)
    WHERE state IN ('uncertain','submitted');
CREATE INDEX agent_history ON agent_journal(application_id, created_at);
