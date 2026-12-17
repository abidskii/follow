#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
# Isolate the test processes from any configured operator or provider credentials.
unset APP_PUBLIC_ORIGIN GMAIL_CLIENT_ID GMAIL_CLIENT_SECRET GMAIL_TOKEN_KEY GMAIL_REDIRECT_URI
unset LLM_SETTINGS_KEY LLM_OLLAMA_ENDPOINT LLM_API_KEY LLM_ENDPOINT LLM_MODEL LLM_PROTOCOL PGSERVICE PGSERVICEFILE PGHOSTADDR
export APP_BIND_ADDRESS=127.0.0.1
export TEST_API_BINARY="${1:-build/dev/reject_api}"
gmail_binary="${2:-build/dev/gmail_integration}"
scratch=$(mktemp -d)
export PGHOST="$scratch" PGDATABASE=postgres PGUSER="$(id -un)" PGPORT=15433
trap 'pg_ctl -D "$scratch/data" -m immediate stop >/dev/null 2>&1 || true; rm -rf "$scratch"' EXIT
initdb -D "$scratch/data" --no-locale --auth-local=trust --auth-host=reject >/dev/null
pg_ctl -D "$scratch/data" -l "$scratch/log" -o "-k $scratch -p $PGPORT -c listen_addresses=''" -w start
sh db/migrations/run.sh &
first=$!
sh db/migrations/run.sh
wait "$first"
# Exercise an upgrade with a pending whole-mailbox page, then undo the fixture.
psql -X -v ON_ERROR_STOP=1 <<'SQL'
BEGIN;
INSERT INTO gmail_connection(mailbox,history_id,snapshot_id,page_token)
    VALUES ('fixture@example.invalid','123','','old-page');
INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
    VALUES ('fixture@example.invalid','old','thread',now(),'sender','subject','preview');
\i db/migrations/005_inbox_sync.sql
DO $$ BEGIN
    ASSERT EXISTS (SELECT FROM gmail_connection WHERE history_id='' AND snapshot_id='' AND page_token='');
    ASSERT EXISTS (SELECT FROM gmail_messages WHERE message_id='old' AND NOT seen_in_scan);
END $$;
INSERT INTO companies(name) VALUES ('Example') RETURNING id AS company_id \gset
INSERT INTO applications(company_id,job_title) VALUES (:company_id,'Engineer') RETURNING id AS app_id \gset
INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
    SELECT 'fixture@example.invalid',id,'thread',now(),'sender','subject','preview'
    FROM unnest(ARRAY['application','unrelated','uncertain','linked','filtered']) id;
INSERT INTO filtered_emails VALUES ('fixture@example.invalid','filtered','shopping');
INSERT INTO email_classifications(mailbox,message_id,kind,company,title,model,decision,application_id)
    SELECT mailbox,message_id,CASE WHEN message_id='linked' THEN 'uncertain' ELSE message_id END,
        '','','fixture',CASE WHEN message_id='linked' THEN 'matched' ELSE 'review' END,
        CASE WHEN message_id='linked' THEN :app_id END
    FROM gmail_messages WHERE message_id NOT IN ('old','filtered');
INSERT INTO background_jobs(kind,mailbox,total,paused)
    VALUES ('classify','fixture@example.invalid',1,true) RETURNING id AS batch_id \gset
INSERT INTO classification_batch_items(job_id,position,mailbox,message_id)
    VALUES (:batch_id,1,'fixture@example.invalid','old');
\i db/migrations/012_job_mail.sql
DO $$ BEGIN
    ASSERT EXISTS (SELECT FROM classification_batch_items i JOIN background_jobs j ON i.job_id=j.id
        WHERE j.paused AND i.message_id='old');
    ASSERT (SELECT count(*) = 2 FROM email_classifications);
    ASSERT (SELECT count(*) = 2 FROM gmail_messages WHERE message_id IN ('application','linked') AND snippet='preview');
    ASSERT (SELECT count(*) = 4 FROM gmail_messages WHERE thread_id || sender || subject || snippet = '');
    ASSERT (SELECT count(*) = 3 FROM filtered_emails WHERE reason='excluded' AND message_id IN ('unrelated','uncertain','filtered'));
END $$;
ROLLBACK;
SQL
export APP_DB_PASSWORD="$(openssl rand -hex 24)"
psql -X -v ON_ERROR_STOP=1 -f db/migrations/runtime.sql
# Provisioning must fail closed if a pre-existing runtime role is privileged.
psql -X -v ON_ERROR_STOP=1 -c "ALTER ROLE reject_runtime CREATEDB"
if psql -X -v ON_ERROR_STOP=1 -f db/migrations/runtime.sql; then
    echo "Unexpectedly accepted a privileged runtime role" >&2
    exit 1
fi
psql -X -v ON_ERROR_STOP=1 -c "ALTER ROLE reject_runtime NOCREATEDB"
psql -X -v ON_ERROR_STOP=1 -c "GRANT pg_read_all_data TO reject_runtime"
if psql -X -v ON_ERROR_STOP=1 -f db/migrations/runtime.sql; then
    echo "Unexpectedly accepted a runtime role with inherited privileges" >&2
    exit 1
fi
psql -X -v ON_ERROR_STOP=1 -c "REVOKE pg_read_all_data FROM reject_runtime"
PGUSER=reject_runtime psql -X -v ON_ERROR_STOP=1 <<'SQL'
DO $$
DECLARE company bigint; app bigint;
BEGIN
    ASSERT current_setting('idle_in_transaction_session_timeout')::interval = interval '120 seconds';
    ASSERT (SELECT count(*) = 12 FROM schema_migrations);
    INSERT INTO companies(name) VALUES ('Fixture') RETURNING id INTO company;
    INSERT INTO applications(company_id, job_title) VALUES (company, 'Engineer') RETURNING id INTO app;
    INSERT INTO application_status_history(application_id,to_status) VALUES (app,'saved');
    BEGIN
        INSERT INTO application_status_history(application_id,to_status) VALUES (app,'saved');
        RAISE EXCEPTION 'duplicate initial entry accepted';
    EXCEPTION WHEN unique_violation THEN NULL;
    END;
    BEGIN
        UPDATE applications SET status = 'unknown' WHERE id = app;
        RAISE EXCEPTION 'invalid status accepted';
    EXCEPTION WHEN check_violation THEN NULL;
    END;
    BEGIN
        DELETE FROM schema_migrations;
        RAISE EXCEPTION 'runtime can alter migration ledger';
    EXCEPTION WHEN insufficient_privilege THEN NULL;
    END;
    DELETE FROM applications WHERE id = app;
    ASSERT NOT EXISTS (SELECT FROM application_status_history WHERE application_id = app);
END $$;
SQL
python3 backend/tests/integration/applications.py
python3 backend/tests/integration/classification.py
python3 backend/tests/integration/jobs.py
PGUSER=reject_runtime "$gmail_binary"
python3 backend/tests/integration/release.py
export FOLLOW_AGENT_BIN="${3:-build/dev/follow_agent}"
PGUSER=reject_runtime python3 backend/tests/integration/agent.py
if [[ ${FOLLOW_BROWSER_TESTS:-0} == 1 ]]; then
    PGUSER=reject_runtime node --test agent/tests/tracker.test.ts
fi
pg_dump --format=custom --file="$scratch/restore.dump" "$PGDATABASE"
createdb release_restore
pg_restore --exit-on-error --single-transaction --dbname=release_restore "$scratch/restore.dump"
PGDATABASE=release_restore sh db/migrations/run.sh
PGDATABASE=release_restore PGUSER=reject_runtime psql -X -v ON_ERROR_STOP=1 <<'SQL'
DO $$ BEGIN
    ASSERT EXISTS (SELECT FROM applications WHERE job_title='private-title-marker');
    ASSERT EXISTS (SELECT FROM agent_journal WHERE state='submitted' AND resolution='operator');
    ASSERT NOT EXISTS (
      SELECT FROM applications a LEFT JOIN LATERAL
        (SELECT to_status FROM application_status_history WHERE application_id=a.id
         ORDER BY id DESC LIMIT 1) h ON true WHERE h.to_status IS DISTINCT FROM a.status);
END $$;
SQL
psql -X -v ON_ERROR_STOP=1 -c "UPDATE schema_migrations SET checksum = 'changed'"
if sh db/migrations/run.sh; then
    echo 'Expected checksum mismatch' >&2
    exit 1
fi
