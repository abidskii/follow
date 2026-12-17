#!/bin/sh
set -eu
cd "$(dirname "$0")"
checksum=$(sha256sum 001_applications.sql)
gmail_checksum=$(sha256sum 002_gmail.sql)
classification_checksum=$(sha256sum 003_classification.sql)
jobs_checksum=$(sha256sum 004_jobs.sql)
inbox_checksum=$(sha256sum 005_inbox_sync.sql)
progress_checksum=$(sha256sum 006_sync_progress.sql)
agent_checksum=$(sha256sum 007_agent.sql)
batch_checksum=$(sha256sum 008_classification_batch.sql)
ai_checksum=$(sha256sum 009_ai_settings.sql)
filter_checksum=$(sha256sum 010_email_filter.sql)
groq_checksum=$(sha256sum 011_groq.sql)
job_mail_checksum=$(sha256sum 012_job_mail.sql)
psql -X -v job_mail_checksum="${job_mail_checksum%% *}" -v groq_checksum="${groq_checksum%% *}" -v filter_checksum="${filter_checksum%% *}" -v ai_checksum="${ai_checksum%% *}" -v batch_checksum="${batch_checksum%% *}" -v agent_checksum="${agent_checksum%% *}" -v progress_checksum="${progress_checksum%% *}" -v inbox_checksum="${inbox_checksum%% *}" -v jobs_checksum="${jobs_checksum%% *}" -v classification_checksum="${classification_checksum%% *}" -v gmail_checksum="${gmail_checksum%% *}" -v ON_ERROR_STOP=1 -v checksum="${checksum%% *}" <<'SQL'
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
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 5) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 5 AND checksum = :'inbox_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 005 checksum mismatch'; END $$;
    \endif
\else
    \i 005_inbox_sync.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (5, :'inbox_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 6) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 6 AND checksum = :'progress_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 006 checksum mismatch'; END $$;
    \endif
\else
    \i 006_sync_progress.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (6, :'progress_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 7) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 7 AND checksum = :'agent_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 007 checksum mismatch'; END $$;
    \endif
\else
    \i 007_agent.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (7, :'agent_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 8) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 8 AND checksum = :'batch_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 008 checksum mismatch'; END $$;
    \endif
\else
    \i 008_classification_batch.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (8, :'batch_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 9) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 9 AND checksum = :'ai_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 009 checksum mismatch'; END $$;
    \endif
\else
    \i 009_ai_settings.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (9, :'ai_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 10) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 10 AND checksum = :'filter_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 010 checksum mismatch'; END $$;
    \endif
\else
    \i 010_email_filter.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (10, :'filter_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 11) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 11 AND checksum = :'groq_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 011 checksum mismatch'; END $$;
    \endif
\else
    \i 011_groq.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (11, :'groq_checksum');
\endif
COMMIT;
BEGIN;
SELECT EXISTS (SELECT FROM public.schema_migrations WHERE version = 12) AS applied,
       EXISTS (SELECT FROM public.schema_migrations WHERE version = 12 AND checksum = :'job_mail_checksum') AS matches
\gset
\if :applied
    \if :matches
    \else
        DO $$ BEGIN RAISE EXCEPTION 'Migration 012 checksum mismatch'; END $$;
    \endif
\else
    \i 012_job_mail.sql
    INSERT INTO public.schema_migrations(version, checksum) VALUES (12, :'job_mail_checksum');
\endif
COMMIT;
SQL
