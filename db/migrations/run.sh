#!/bin/sh
set -eu
cd "$(dirname "$0")"
checksum=$(sha256sum 001_applications.sql)
gmail_checksum=$(sha256sum 002_gmail.sql)
classification_checksum=$(sha256sum 003_classification.sql)
jobs_checksum=$(sha256sum 004_jobs.sql)
psql -X -v jobs_checksum="${jobs_checksum%% *}" -v classification_checksum="${classification_checksum%% *}" -v gmail_checksum="${gmail_checksum%% *}" -v ON_ERROR_STOP=1 -v checksum="${checksum%% *}" <<'SQL'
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
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 3) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 3 AND checksum = :'classification_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 003 checksum mismatch'; END $$;
    \endif
\else
    \i 003_classification.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (3, :'classification_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 4) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 4 AND checksum = :'jobs_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 004 checksum mismatch'; END $$;
    \endif
\else
    \i 004_jobs.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (4, :'jobs_checksum');
\endif
COMMIT;
SQL
