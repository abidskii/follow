-- Keep opaque references for deduplication and outstanding batch items.
SELECT pg_advisory_xact_lock(723645983);
SELECT pg_advisory_xact_lock(723645984);
SELECT pg_advisory_xact_lock(723645985);
UPDATE filtered_emails SET reason='excluded' WHERE reason <> 'excluded';
WITH removed AS (
    DELETE FROM email_classifications
    WHERE kind IN ('unrelated','uncertain') AND application_id IS NULL
    RETURNING mailbox,message_id
)
INSERT INTO filtered_emails(mailbox,message_id,reason)
SELECT mailbox,message_id,'excluded' FROM removed ON CONFLICT DO NOTHING;

UPDATE gmail_messages m SET sender='',subject='',snippet='',thread_id=''
WHERE NOT EXISTS (
    SELECT FROM email_classifications c
    WHERE c.mailbox=m.mailbox AND c.message_id=m.message_id
);
