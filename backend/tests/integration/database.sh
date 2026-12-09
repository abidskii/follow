#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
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
export APP_DB_PASSWORD="$(openssl rand -hex 24)"
psql -X -v ON_ERROR_STOP=1 -f db/migrations/runtime.sql
PGUSER=reject_runtime psql -X -v ON_ERROR_STOP=1 <<'SQL'
DO $$
DECLARE company bigint; app bigint;
BEGIN
    ASSERT (SELECT count(*) = 2 FROM schema_migrations);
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
PGUSER=reject_runtime "$gmail_binary"
psql -X -v ON_ERROR_STOP=1 -c "UPDATE schema_migrations SET checksum = 'changed'"
if sh db/migrations/run.sh; then
    echo 'Expected checksum mismatch' >&2
    exit 1
fi
