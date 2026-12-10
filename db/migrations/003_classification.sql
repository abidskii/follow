CREATE TABLE email_classifications (
    mailbox text NOT NULL,
    message_id text NOT NULL,
    kind text NOT NULL CHECK (kind IN ('unrelated','uncertain','application','assessment','interview','offer','rejection','other_job')),
    company text NOT NULL,
    title text NOT NULL,
    model text NOT NULL,
    decision text NOT NULL CHECK (decision IN ('review','matched','ignored')),
    application_id bigint REFERENCES applications(id) ON DELETE SET NULL,
    PRIMARY KEY (mailbox,message_id),
    FOREIGN KEY (mailbox,message_id) REFERENCES gmail_messages ON DELETE CASCADE
);
