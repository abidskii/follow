CREATE TABLE gmail_connection (
    singleton boolean PRIMARY KEY DEFAULT true CHECK (singleton),
    mailbox text UNIQUE NOT NULL,
    refresh_secret text,
    history_id text NOT NULL DEFAULT '',
    snapshot_id text NOT NULL DEFAULT '',
    page_token text NOT NULL DEFAULT ''
);

CREATE TABLE gmail_messages (
    mailbox text NOT NULL REFERENCES gmail_connection(mailbox) ON DELETE CASCADE,
    message_id text NOT NULL,
    thread_id text NOT NULL,
    received_at timestamptz NOT NULL,
    sender text NOT NULL,
    subject text NOT NULL,
    snippet text NOT NULL,
    seen_in_scan boolean NOT NULL DEFAULT true,
    PRIMARY KEY (mailbox, message_id)
);

CREATE INDEX gmail_received_idx ON gmail_messages(received_at DESC, message_id DESC);
