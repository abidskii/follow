\getenv runtime_password APP_DB_PASSWORD
BEGIN;
SELECT pg_advisory_xact_lock(723645982);
DO $$ BEGIN
    IF current_user = 'reject_runtime' OR EXISTS
      (SELECT FROM pg_roles WHERE rolname='reject_runtime' AND
       (rolsuper OR rolcreatedb OR rolcreaterole OR rolreplication OR rolbypassrls
        OR NOT rolcanlogin
        OR EXISTS (SELECT FROM pg_auth_members WHERE member = pg_roles.oid)
        OR EXISTS (SELECT FROM pg_database WHERE datname = current_database() AND datdba = pg_roles.oid)
        OR EXISTS (SELECT FROM pg_class WHERE relnamespace = 'public'::regnamespace AND relowner = pg_roles.oid))) THEN
      RAISE EXCEPTION 'Migration and runtime roles must be separate and runtime must be unprivileged';
    END IF;
END $$;
SELECT 'CREATE ROLE reject_runtime LOGIN' WHERE NOT EXISTS
    (SELECT FROM pg_roles WHERE rolname = 'reject_runtime')
\gexec
ALTER ROLE reject_runtime PASSWORD :'runtime_password';
ALTER ROLE reject_runtime SET statement_timeout = '30s';
ALTER ROLE reject_runtime SET lock_timeout = '5s';
ALTER ROLE reject_runtime SET idle_in_transaction_session_timeout = '120s';
GRANT USAGE ON SCHEMA public TO reject_runtime;
GRANT SELECT ON schema_migrations, companies, applications, application_status_history TO reject_runtime;
GRANT INSERT, UPDATE ON companies TO reject_runtime;
GRANT INSERT, UPDATE, DELETE ON applications TO reject_runtime;
GRANT INSERT ON application_status_history TO reject_runtime;
GRANT SELECT, INSERT, UPDATE, DELETE ON gmail_connection TO reject_runtime;
GRANT SELECT, INSERT, DELETE, UPDATE (seen_in_scan,thread_id,sender,subject,snippet) ON gmail_messages TO reject_runtime;
GRANT SELECT, INSERT, UPDATE (decision, application_id) ON email_classifications TO reject_runtime;
GRANT SELECT, INSERT, UPDATE ON background_jobs TO reject_runtime;
GRANT SELECT, INSERT, UPDATE (state, authorized_at, resolved_at, resolution) ON agent_journal TO reject_runtime;
GRANT SELECT, INSERT, DELETE ON classification_batch_items TO reject_runtime;
GRANT SELECT, INSERT, UPDATE, DELETE ON ai_settings TO reject_runtime;
GRANT SELECT, INSERT, DELETE ON filtered_emails TO reject_runtime;
COMMIT;
