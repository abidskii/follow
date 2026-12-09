#!/bin/sh
set -eu
cd "$(dirname "$0")"
checksum=$(sha256sum 001_applications.sql)
gmail_checksum=$(sha256sum 002_gmail.sql)
psql -X -v gmail_checksum="${gmail_checksum%% *}" -v ON_ERROR_STOP=1 -v checksum="${checksum%% *}" <<'SQL'
SELECT pg_advisory_lock(723645982);
\i bootstrap.sql
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 1) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 1 AND checksum = :'checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 001 checksum mismatch'; END $$;
    \endif
\else
    \i 001_applications.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (1, :'checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 2) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 2 AND checksum = :'gmail_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 002 checksum mismatch'; END $$;
    \endif
\else
    \i 002_gmail.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (2, :'gmail_checksum');
\endif
COMMIT;
SQL
