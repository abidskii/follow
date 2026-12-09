\getenv runtime_password APP_DB_PASSWORD
BEGIN;
SELECT pg_advisory_xact_lock(723645982);
SELECT 'CREATE ROLE reject_runtime LOGIN' WHERE NOT EXISTS
    (SELECT FROM pg_roles WHERE rolname = 'reject_runtime')
\gexec
ALTER ROLE reject_runtime PASSWORD :'runtime_password';
GRANT USAGE ON SCHEMA public TO reject_runtime;
GRANT SELECT ON schema_migrations, companies, applications, application_status_history TO reject_runtime;
GRANT INSERT, UPDATE ON companies TO reject_runtime;
GRANT INSERT, UPDATE, DELETE ON applications TO reject_runtime;
GRANT INSERT ON application_status_history TO reject_runtime;
GRANT SELECT, INSERT, UPDATE, DELETE ON gmail_connection TO reject_runtime;
GRANT SELECT, INSERT, DELETE, UPDATE (seen_in_scan) ON gmail_messages TO reject_runtime;
COMMIT;
