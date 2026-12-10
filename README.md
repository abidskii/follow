# Follow

Follow is a private job application tracker for one operator. The React dashboard and C++ API share one origin. PostgreSQL stores applications, status history, imported Gmail previews, classifications and background jobs.

## Start on a local machine

Install Docker Engine, Docker Compose and Buildx. On Arch Linux the packages are `docker`, `docker-compose` and `docker-buildx`. Start Docker with `sudo systemctl start docker`. Run the following commands from this repository. Use `sudo docker` if your account requires it.

For a new installation, create a private `.env`. This command refuses to replace an existing file.

```bash
(umask 077; set -C
 printf 'POSTGRES_PASSWORD=%s\nAPP_DB_PASSWORD=%s\n' "$(openssl rand -hex 32)" "$(openssl rand -hex 32)" > .env)
docker compose up --build --wait
```

Open [the dashboard](http://127.0.0.1:8080). Create an application, open its title to edit it or inspect its status history, and use Analytics for submission and response statistics. Gmail and model credentials are optional. Stop with `docker compose down`. Keep the database volume and passwords for the next start.

## Configuration and data

| Settings | Purpose |
| --- | --- |
| `POSTGRES_USER`, `POSTGRES_DB`, `POSTGRES_PASSWORD` | Database owner, database name and bootstrap password. Defaults for the first two are `reject`. Reserve `reject_runtime` for the API. |
| `APP_DB_PASSWORD` | Password for the limited runtime login. The migration service provisions this login and its grants. |
| `APP_HOST_PORT`, `APP_PUBLIC_ORIGIN` | Loopback port (default 8080) and optional exact external HTTPS origin. |
| `GMAIL_CLIENT_ID`, `GMAIL_CLIENT_SECRET`, `GMAIL_REDIRECT_URI`, `GMAIL_TOKEN_KEY` | Read-only OAuth client, callback and stable 32-byte hex encryption key. Back up the key separately from the database. |
| `LLM_PROTOCOL`, `LLM_ENDPOINT`, `LLM_MODEL`, `LLM_API_KEY` | Optional classification provider. Use HTTPS for remote inference. Classification transmits the selected message’s sender, subject and preview to that endpoint. |
| `JOB_WORKERS`, `JOB_TIMEOUT_SECONDS` | Pool size and attempt deadline. Defaults are two workers and 120 seconds. |
| `APP_IMAGE` | Image reference for deploying a published build. Defaults to `follow-app:local`. |

The database contains private application text and email previews. Token encryption covers Gmail refresh tokens. Protect the host, volume, backups and secret configuration accordingly. Do not share rendered Compose configuration or database dumps. Gmail disconnect revokes authorization and removes the mailbox’s local imports. Job classification can link mail to an existing application or queue it for manual review. [Feature setup and API behavior](ROADMAP.md)

## Private access and authentication

The default port is bound to IPv4 loopback. Anyone able to reach that port has operator access, including other local users and containers sharing its Docker network. Use a trusted machine and keep untrusted workloads off that network. Gmail OAuth authorizes mailbox access. Operator authentication for remote access belongs at the HTTPS ingress.

For remote access install Caddy 2.8+ on the same trusted host, point a DNS name at the host, and allow inbound HTTPS and certificate issuance. The supplied Caddy configuration requires a password for every route, including static assets, API requests and the OAuth callback.

1. Generate a strong operator password. Run `caddy hash-password` interactively and retain the resulting hash in the Caddy service’s protected environment.
2. Set `TRACKER_HOST` to your DNS name and `TRACKER_PASSWORD_HASH` to the complete hash. Set `TRACKER_UPSTREAM` if the backend uses a different loopback port. Install [the Caddyfile](deploy/ingress/Caddyfile) with those variables available to the Caddy service, validate it with `caddy validate --config /etc/caddy/Caddyfile`, then reload Caddy.
3. Set `APP_PUBLIC_ORIGIN=https://your-hostname` in the app environment and recreate it with Compose. Keep the loopback port binding. For Gmail, update the Google client registration and `GMAIL_REDIRECT_URI` to the exact public origin followed by `/api/v1/gmail/callback`.
4. Verify unauthenticated access to `/api/v1/dashboard` through the public URL returns 401. Sign in as `operator` and verify the dashboard loads. Caddy handles TLS and removes the ingress Authorization header before proxying. [Caddy authentication reference](https://caddyserver.com/docs/caddyfile/directives/basic_auth)

The app validates the Host header and browser origins on writes. The container runs with a read-only root filesystem as UID 65534, drops Linux capabilities, and uses bounded temporary filesystems. HTTP body, connection and idle-time limits bound request handling. Runtime database sessions use a 30-second statement timeout and a five-second lock timeout. Workers apply additional attempt deadlines.

## Database operations and recovery

Compose waits for the database and migration service before starting the API. The migration runner serializes schema changes and verifies the checksum of every applied migration. Add forward migrations for future changes. A checksum mismatch requires investigation against the deployed revision. Application version checks and history changes share a transaction. A stale mutation returns HTTP 409.

Take a consistent custom-format backup with restrictive permissions. Choose a new backup filename each time. Store backups encrypted off-host along with the release revision. Keep a separate, recoverable copy of the secrets.

```bash
(umask 077; set -C
 docker compose exec -T db sh -c 'exec pg_dump -U "$POSTGRES_USER" -d "$POSTGRES_DB" -Fc' > follow-backup.dump)
```

Check the command’s exit status before retaining the archive. To rehearse recovery, use a **separate Compose project with an empty volume**, the same release checkout, a different loopback port and a dedicated environment file. Provision the database and roles first, then restore into a fresh database. For example, in the recovery checkout with its own environment:

```bash
docker compose -p follow-recovery up -d --wait db
docker compose -p follow-recovery run --rm migrate
docker compose -p follow-recovery exec -T db sh -c 'createdb -U "$POSTGRES_USER" follow_restored'
docker compose -p follow-recovery exec -T db sh -c 'pg_restore -U "$POSTGRES_USER" -d follow_restored --no-owner --single-transaction --exit-on-error' < follow-backup.dump
```

Set `POSTGRES_DB=follow_restored` in the recovery environment before running `docker compose -p follow-recovery up -d --build --wait`. Use the original Gmail key for token recovery. Isolate the rehearsal from external providers because restored queued jobs may resume. Verify readiness, sample application details and their histories, counts, mailbox state and job states before directing traffic to a recovered deployment.

## Monitoring and troubleshooting

- `docker compose ps -a` shows service health and migration exit status. A successful one-shot migration exits with code zero.
- `/health/live` checks the process. `/health/ready` requires a database connection and the expected set of migration versions. A database outage should produce 503 for readiness while liveness continues to return 200.
- Use `docker compose logs --tail=100 app migrate` locally. Request logs contain generated request IDs, route patterns, status and elapsed microseconds. Compose rotates local logs at 10 MiB and retains three files per service. An API response’s `X-Request-ID` identifies its log entry. Configure proxy logging to omit query strings and authorization headers, especially on the OAuth callback.
- For HTTP 403, check the public origin, proxy Host forwarding and browser origin. For repeated readiness failures, inspect the migration result, database connectivity and runtime login. Existing volumes keep the database owner password from initial provisioning.
- For worker deadlines or retry failures, inspect the dashboard job state and provider configuration. During shutdown workers stop claiming jobs and interrupted work can resume on restart.

## Testing and delivery

Local backend tests require a non-root user, PostgreSQL server and client tools on PATH, CMake, Ninja, a C++23 compiler, GoogleTest and the libraries listed in the [build configuration](deploy/docker/Dockerfile). Frontend builds use Node 24.

```bash
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
npm ci --prefix frontend && npm run build --prefix frontend
bash deploy/docker/smoke.sh
```

CTest starts disposable databases and synthetic provider fixtures. The release smoke test uses an isolated project and ephemeral port and verifies the compiled image, container user, database restart, persistence, and authenticated HTTPS ingress.

GitHub Actions verifies pull requests, main pushes and version tags. A `v*` tag publishes the tested Linux image to GHCR under its source commit SHA after all checks pass. Grant the workflow permission to write repository packages and restrict who may create release tags. No host credentials are required by CI.

To deploy a published build, check out its matching source revision for the migration files and Compose configuration. Back up the database, set `APP_IMAGE` to the published GHCR image reference (prefer its digest), authenticate to GHCR if the package is private, then run `docker compose pull app && docker compose up -d --no-build --wait`. Verify both health endpoints and a read-only application request. For rollback, use the previous image with its matching schema. Restore the pre-upgrade backup into a separate volume when the prior release cannot read the new schema.
