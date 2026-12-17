# Follow

Follow is a private job application tracker for one operator. The React dashboard and C++ API share one origin. PostgreSQL stores applications, status history, job-related Gmail previews, classifications and background jobs.
See the [AI harness guide](agent/README.md) for optional job discovery, cover letter drafts and individually approved submissions.


## Start on a local machine

Install Docker Engine, Docker Compose and Buildx. On Arch Linux the packages are `docker`, `docker-compose` and `docker-buildx`. Start Docker with `sudo systemctl start docker`. Run the following commands from this repository. Use `sudo docker` if your account requires it.

For a new installation, create a private `.env`. This command refuses to replace an existing file.

```bash
(umask 077; set -C
 printf 'POSTGRES_PASSWORD=%s\nAPP_DB_PASSWORD=%s\n' "$(openssl rand -hex 32)" "$(openssl rand -hex 32)" > .env)
docker compose up --build --wait
```

Open [the dashboard](http://127.0.0.1:8080). Create an application, open its title to edit it or inspect its status history, and use [Analytics](http://127.0.0.1:8080/#analytics) for submission and response statistics. Open [Gmail](http://127.0.0.1:8080/#gmail) to connect a mailbox, sync Inbox messages and review matches. Open **Gmail → AI settings** to choose a provider, enter a model ID and test a synthetic email. Gmail and model credentials are optional. Stop with `docker compose down`. Keep the database volume and passwords for the next start.

## Configuration and data

| Settings | Purpose |
| --- | --- |
| `POSTGRES_USER`, `POSTGRES_DB`, `POSTGRES_PASSWORD` | Database owner, database name and bootstrap password. Defaults for the first two are `reject`. Reserve `reject_runtime` for the API. |
| `APP_DB_PASSWORD` | Password for the limited runtime login. The migration service provisions this login and its grants. |
| `APP_HOST_PORT`, `APP_PUBLIC_ORIGIN` | Loopback port (default 8080) and optional exact external HTTPS origin. |
| `GMAIL_CLIENT_ID`, `GMAIL_CLIENT_SECRET`, `GMAIL_REDIRECT_URI`, `GMAIL_TOKEN_KEY` | Read-only OAuth client, callback and stable 32-byte hex encryption key. Back up the key separately from the database. |
| `LLM_SETTINGS_KEY` | Optional dedicated key for encrypting saved cloud credentials. Generate with `openssl rand -hex 32`. Falls back to a separate derived key from `GMAIL_TOKEN_KEY`. Back up the chosen secret separately from the database. |
| `LLM_OLLAMA_ENDPOINT` | Ollama chat URL reachable by the backend. Compose defaults to `http://host.docker.internal:11434/api/chat`. Native builds default to `http://127.0.0.1:11434/api/chat`. |
| `LLM_PROTOCOL`, `LLM_ENDPOINT`, `LLM_MODEL`, `LLM_API_KEY` | Optional classification provider. Use HTTPS for remote inference. Classification sends the sender, subject and preview of messages that pass the local pre-filter. Choose Balanced (default), Strict or Off in AI settings. [Setup and batch controls](ROADMAP.md#7-llm-email-classification) |
| `JOB_WORKERS`, `JOB_TIMEOUT_SECONDS` | Pool size and attempt deadline. Defaults are two workers and 120 seconds. |
| `APP_IMAGE` | Image reference for deploying a published build. Defaults to `follow-app:local`. |

Gmail sync indexes Inbox message IDs and dates. Classification fetches each pending preview from Gmail into memory. Your AI provider can receive unrelated previews that pass the local filter. Follow keeps the sender, subject, preview and thread ID only for job-related or manually linked messages. Skipped, unrelated and uncertain messages retain a reference and an exclusion marker to avoid repeat processing.

**Upgrade notice** Migration 012 permanently clears previously saved pending and excluded previews from the tracker. Gmail originals and existing backups are unchanged. Pending messages require a connected mailbox for classification.

The database contains private application text and email previews. Token encryption covers Gmail refresh tokens. Protect the host, volume, backups and secret configuration accordingly. Do not share rendered Compose configuration or database dumps. Gmail disconnect revokes authorization and removes the mailbox’s local imports. Job classification can link mail to an existing application or queue it for manual review. [Feature setup and API behavior](ROADMAP.md)

## Private access and authentication

The default port is bound to IPv4 loopback. Anyone able to reach that port has operator access, including other local users and containers sharing its Docker network. Use a trusted machine and keep untrusted workloads off that network. Gmail OAuth authorizes mailbox access. Operator authentication for remote access belongs at the HTTPS ingress.

For remote access install Caddy 2.8+ on the same trusted host, point a DNS name at the host, and allow inbound HTTPS and certificate issuance. The supplied Caddy configuration requires a password for every route, including static assets, API requests and the OAuth callback.

1. Generate a strong operator password. Run `caddy hash-password` interactively and retain the resulting hash in the Caddy service’s protected environment.
2. Set `TRACKER_HOST` to your DNS name and `TRACKER_PASSWORD_HASH` to the complete hash. Set `TRACKER_UPSTREAM` if the backend uses a different loopback port. Install [the Caddyfile](deploy/ingress/Caddyfile) with those variables available to the Caddy service, validate it with `caddy validate --config /etc/caddy/Caddyfile`, then reload Caddy.
3. Set `APP_PUBLIC_ORIGIN=https://your-hostname` in the app environment and recreate it with Compose. Keep the loopback port binding. For Gmail, update the Google client registration and `GMAIL_REDIRECT_URI` to the exact public origin followed by `/api/v1/gmail/callback`.
4. Verify unauthenticated access to `/api/v1/dashboard` through the public URL returns 401. Sign in as `operator` and verify the dashboard loads. Caddy handles TLS and removes the ingress Authorization header before proxying. [Caddy authentication reference](https://caddyserver.com/docs/caddyfile/directives/basic_auth)

Check the access boundary after changing the proxy, DNS or port mapping. Replace the example host with the public host. The first request must return 401. The second prompts for the operator password and must return 200. Never put the password in the URL.

```bash
curl -sS -o /dev/null -w '%{http_code}\n' https://tracker.example.org/api/v1/dashboard
curl -sS -u operator -o /dev/null -w '%{http_code}\n' https://tracker.example.org/api/v1/dashboard
docker compose port app 8080
```

If the first request succeeds, withdraw public access until the authentication boundary is restored. Confirm the app port reports a loopback address. Keep the Caddy upstream on the host loopback interface and keep its management endpoint private. To rotate operator credentials, generate a new hash and restart Caddy with the updated environment. Verify the old password fails. Changing the operator password does not rotate the database login or Gmail encryption key.

## Runtime limits and isolation

PostgreSQL and the one-shot migration service use the internal database network. Only the app also joins the default network for provider access and proxy traffic. Neither database service publishes a host port. The Docker build copies selected inputs from the checkout. Keep private files outside the frontend public and source directories, which become browser assets.

The app validates the Host header and browser origins on writes. The container runs with a read-only root filesystem as UID 65534, drops Linux capabilities, and uses bounded temporary filesystems. HTTP body, connection and idle-time limits bound request handling. Compose gives the app 512 MiB of memory, a 128-process limit, an init process and a 30-second shutdown window. The migration service runs with a read-only root, no Linux capabilities, 128 MiB of memory and a 32-process limit.

| Resource | Limit and operator action |
| --- | --- |
| Application HTTP work | Four workers and a backlog threshold of 32 pending requests. |
| Gmail HTTP work | Two workers and a backlog threshold of 16 pending requests. Queued background jobs use the separate `JOB_WORKERS` pool. |
| HTTP overload | A busy queue returns 503 with `Retry-After: 1`. Respect the delay. If a connection drops during a write, check the stored record or job before resubmitting. |
| Database sessions | Runtime logins have a 30-second statement timeout, five-second lock timeout and 120-second idle transaction timeout. Inspect blocking transactions if requests time out repeatedly. |
| Provider requests | Gmail and model connection attempts have a five-second limit. Background workers also enforce the configured attempt deadline. |

For planned maintenance, stop accepting remote traffic and run `docker compose stop app` before changing database credentials or applying migrations. The next startup can resume queued work. Check Gmail job status after a forced stop because a provider request can repeat.

## Database operations and recovery

Compose waits for the database and migration service before starting the API. The migration runner serializes schema changes and verifies the checksum of every applied migration. Add forward migrations for future changes. A checksum mismatch requires investigation against the deployed revision. Application version checks and history changes share a transaction. A stale mutation returns HTTP 409.

Provision a dedicated `reject_runtime` login through the migration service. Provisioning refuses privileged flags, disabled logins, other role memberships, database ownership and ownership of relations in the public schema. If it fails, inspect the role and object owners with the database administrator. Avoid granting administrator privileges to get past a startup failure.

The build embeds each numbered SQL file’s version and SHA-256 checksum. Readiness compares those values with the database ledger. This checks release compatibility. It does not detect arbitrary manual changes to table definitions. If readiness reports a mismatch, compare the checkout and deployed image with the recorded migration versions. Recover the original migration files and apply forward changes through the runner. Never edit the ledger to silence a mismatch.

```bash
sha256sum db/migrations/[0-9][0-9][0-9]_*.sql
docker compose exec -T db sh -c 'psql -X -U "$POSTGRES_USER" -d "$POSTGRES_DB" -c "SELECT version, checksum FROM schema_migrations ORDER BY version"'
```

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
- `/health/live` checks the process. `/health/ready` requires a database connection and matching migration versions and checksums. A database outage should produce 503 for readiness while liveness continues to return 200.
- Use `docker compose logs --tail=100 app migrate` locally. Request logs contain generated request IDs, route patterns, status and elapsed microseconds. Compose rotates local logs at 10 MiB and retains three files per service. An API response’s `X-Request-ID` identifies its log entry. Configure proxy logging to omit query strings and authorization headers, especially on the OAuth callback.
- For HTTP 403, check the public origin, proxy Host forwarding and browser origin. For repeated readiness failures, inspect the migration result, database connectivity and runtime login. Existing volumes keep the database owner password from initial provisioning.
- Groq requests from the app are spaced 6.1 seconds apart to stay within 10 requests per minute. Other usage of the same account, token limits and daily quotas can still trigger a limit. If classification pauses, check the alert in Follow. Open **Gmail → Email classification** and choose **Resume** once the wait ends and quota is available. The current email stays pending.
- For worker deadlines or retry failures, inspect the dashboard job state and provider configuration. During shutdown workers stop claiming jobs and interrupted work can resume on restart.

## Testing and delivery

Local backend tests require a non-root user, PostgreSQL server and client tools on PATH, CMake, Ninja, a C++23 compiler, GoogleTest and the libraries listed in the [build configuration](deploy/docker/Dockerfile). Frontend builds use Node 24.

```bash
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
npm ci --prefix frontend && npm run build --prefix frontend
SMOKE_BROWSER=/usr/bin/firefox bash deploy/docker/smoke.sh
```

CTest starts disposable databases and synthetic provider fixtures. The release smoke test uses an isolated project and ephemeral port and verifies the compiled image, container user, database restart, persistence, and authenticated HTTPS ingress.

Set `SMOKE_BROWSER` to an installed Firefox or Chrome executable. The browser check uses Puppeteer Core from the clean frontend install and only runs against the temporary project. It checks an existing record and its history, separate pages, theme persistence, URL filters and mobile layout. Omitting the variable skips the browser portion locally. To validate an already built image, set `SMOKE_PREBUILT_IMAGE` to its local reference. The smoke test removes its randomly named project and volume on exit.

GitHub Actions verifies pull requests, main pushes and version tags. The image job requires the Chrome browser test and runs the authenticated ingress checks. Before publishing, a separate job checks the image archive against the SHA-256 digest from the image job. A `v*` tag publishes the tested Linux image to GHCR under its source commit SHA after all checks pass. Grant the workflow permission to write repository packages and restrict who may create release tags. No host credentials are required by CI.

To deploy a published build, check out its matching source revision for the migration files and Compose configuration. Back up the database, set `APP_IMAGE` to the published GHCR image reference (prefer its digest), authenticate to GHCR if the package is private, then run `docker compose pull app && docker compose up -d --no-build --wait`. Verify both health endpoints and a read-only application request. For rollback, use the previous image with its matching schema. Restore the pre-upgrade backup into a separate volume when the prior release cannot read the new schema.
