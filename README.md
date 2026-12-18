# Follow

Follow is a private job application tracker for one person. Track applications and status changes, see how often you get responses and interviews, and optionally use AI to match Gmail updates to jobs you’re tracking.

The dashboard and analytics work without Gmail or an AI account. Follow runs a React and TypeScript frontend, a C++23 API and PostgreSQL 18.

[Quick start](#start-on-a-local-machine) · [Gmail setup](#connect-gmail) · [AI settings](#choose-an-ai-provider) · [Live activity](#watch-classification-activity) · [Troubleshooting](#monitoring-and-troubleshooting) · [Development](#testing-and-delivery)

## Start on a local machine

Install Docker Engine, Docker Compose, Buildx and OpenSSL. On Arch Linux, install the packages and start Docker with these commands.

```bash
sudo pacman -S --needed docker docker-compose docker-buildx openssl
sudo systemctl start docker
```

Run the following commands from the repository root. Use `sudo docker` if your account requires it.

### First run

For a new installation, create a private `.env` with two randomly generated database passwords. This command refuses to overwrite an existing file. If you already have a database, keep its original passwords.

```bash
(umask 077; set -C
 printf 'POSTGRES_PASSWORD=%s\nAPP_DB_PASSWORD=%s\n' "$(openssl rand -hex 32)" "$(openssl rand -hex 32)" > .env)
```

Build and start Follow, then open **[http://127.0.0.1:8080](http://127.0.0.1:8080)**.

```bash
docker compose up -d --build --wait
```

The default installation is for a trusted local machine. Anyone who can reach the app port can access your data. Read [Private access and authentication](#private-access-and-authentication) before exposing it remotely.

### Everyday commands

| Task | Command |
| --- | --- |
| Start an existing installation | `docker compose up -d --wait` |
| Check services and migrations | `docker compose ps -a` |
| Rebuild after pulling code changes | `docker compose up -d --build --wait` |
| Stop Follow and keep the database volume | `docker compose down` |

Keep your `.env` and database volume. The `-v` option on `docker compose down` deletes the volume. Before upgrading an existing installation, review [what Follow stores](#what-follow-stores) and [back up the database](#database-operations-and-recovery).

## Using Follow

| Page | What you can do |
| --- | --- |
| [Dashboard](http://127.0.0.1:8080/#dashboard) | Choose **New application** to add a job. Search, sort or filter by status. Open a job title to edit the record or see its history. |
| [Analytics](http://127.0.0.1:8080/#analytics) | Review application volume, response rates, interview rates and monthly trends. |
| [Gmail](http://127.0.0.1:8080/#gmail) | Connect your mailbox, sync the Inbox, configure AI, read classified emails and review matches. |
| [Email classification](http://127.0.0.1:8080/#gmail/classification) | Start a single classification or a batch, follow live results, pause, resume or cancel. |

The optional [AI harness](agent/README.md) supports job discovery, cover letter drafts and individually approved submissions. See [PROJECT.md](PROJECT.md) for the architecture and [ROADMAP.md](ROADMAP.md) for feature details and API behavior.

## Connect Gmail

1. Enable the Gmail API in your Google Cloud project. Set up OAuth consent for the `https://www.googleapis.com/auth/gmail.readonly` scope. If the app is in testing, add your Gmail account as a test user.
2. Create an OAuth client of type **Web application**. Register `http://127.0.0.1:8080/api/v1/gmail/callback` as an authorized redirect URI for the default local installation.
3. Generate a token encryption key once with `openssl rand -hex 32`. Add the following values to the existing private `.env`, replacing the placeholders. Keep the same key across restarts and restores.

```dotenv
GMAIL_CLIENT_ID=<Google OAuth client ID>
GMAIL_CLIENT_SECRET=<Google OAuth client secret>
GMAIL_REDIRECT_URI=http://127.0.0.1:8080/api/v1/gmail/callback
GMAIL_TOKEN_KEY=<64 hexadecimal characters from OpenSSL>
```

4. Run `docker compose up -d --wait` to apply the environment changes. Open [Gmail](http://127.0.0.1:8080/#gmail), select **Connect Gmail** and grant read-only access.
5. Select **Sync Gmail**. The button stays disabled while the sync runs. The progress panel disappears when it finishes. Later syncs pick up Inbox changes.

**Syncing alone never calls the AI provider.** Sync indexes Inbox messages and excludes archived mail, Spam and Trash. Classification is a separate action.

## Choose an AI provider

Open **Gmail → AI settings**. Choose Groq, OpenAI, Google Gemini, OpenRouter, Ollama or a custom server endpoint. Select a model that supports structured JSON responses.

- **Groq** preselects `openai/gpt-oss-20b`. Enter a [Groq API key](https://console.groq.com/keys) and change the model ID if needed.
- **Ollama** uses an installed model on a host reachable from the backend. See `LLM_OLLAMA_ENDPOINT` below.
- **Custom endpoint** uses the server’s `LLM_*` settings. See [Configuration and data](#configuration-and-data).

Choose how much mail to send to the provider with **Email pre-filter**.

| Mode | Which previews reach the model |
| --- | --- |
| **Balanced** (default) | Skips obvious unrelated mail and forwards ambiguous messages. |
| **Strict** | Forwards only messages with hiring signals. This can miss job updates. |
| **Off** | Forwards every available pending message. |

**Test connection** sends a synthetic email and validates the response. Select **Save settings** to apply your choices. Finish or cancel an active classification before changing providers. Provider charges may apply to tests and classification.

## Watch classification activity

1. Open [Gmail → Email classification](http://127.0.0.1:8080/#gmail/classification). Try **Classify next email** to process the newest pending message. **Classify all** takes a snapshot of the pending Inbox at the start of the batch.
2. Watch **Classification activity** for the email number, attempt, current stage, model and elapsed time. The page checks for updates every half second during active processing. Fast steps may finish between updates.
3. To identify a message in progress, enable **Show sender and subject while classifying**. This can briefly reveal unrelated mail. The setting resets when you leave the page.
4. Expand a row in **Recent results** to inspect the outcome, HTTP status, request duration and validated model response when available. Locally filtered messages have no model response. Discarded results omit company and title.
5. Choose **Back to Gmail** to review the results. Click a **Classified emails** row to read the message. The **Email update** column describes the email, while **Status** shows the linked application’s current status or the review decision.

Follow links a confident match when the company and job title identify one application. Use **Needs review** to link ambiguous matches or dismiss them. Classification and linking leave application status and history unchanged.

**Pause** takes effect after the current email. **Resume** continues the batch. **Cancel** keeps completed results. If a provider returns HTTP 429, Follow pauses automatically and shows when you can resume. See [Troubleshooting](#monitoring-and-troubleshooting).

## What Follow stores

| Stage | Data handling |
| --- | --- |
| Sync | Follow indexes message IDs and received dates under the connected mailbox. |
| Classification | Follow fetches previews into memory. The selected provider receives the sender, subject and preview of messages that pass the local filter. These can include unrelated mail. |
| Saved results | Follow keeps job-related or manually linked previews and classifications. Skipped, unrelated and uncertain messages retain a reference and exclusion marker to prevent repeat processing. |
| Activity | The latest ten attempts stay in server memory until a new classification job, mailbox disconnect or restart. Batch progress persists in PostgreSQL. Viewing activity makes no extra model calls. |
| Reading an email | Follow requests the full body from Gmail on demand and displays it as text. It uses the saved preview if the body is unavailable. Full bodies are neither stored in the tracker nor sent to the model. |
| Disconnect | Follow revokes access and removes the mailbox’s local imports. Gmail originals and tracked applications remain intact. |

**Upgrading from before migration 012** permanently clears pending and excluded previews from the tracker. Gmail originals and existing backups are unchanged. Pending messages require a connected mailbox for classification.

## Configuration and data

| Settings | Purpose |
| --- | --- |
| `POSTGRES_USER`, `POSTGRES_DB`, `POSTGRES_PASSWORD` | Database owner, database name and bootstrap password. Defaults for the first two are `reject`. Reserve `reject_runtime` for the API. |
| `APP_DB_PASSWORD` | Password for the limited runtime login. The migration service provisions this login and its grants. |
| `APP_HOST_PORT`, `APP_PUBLIC_ORIGIN` | Loopback port (default 8080) and optional exact external HTTPS origin. |
| `GMAIL_CLIENT_ID`, `GMAIL_CLIENT_SECRET`, `GMAIL_REDIRECT_URI`, `GMAIL_TOKEN_KEY` | Read-only OAuth client, callback and stable 32-byte hex encryption key. Back up the key separately from the database. |
| `LLM_SETTINGS_KEY` | Optional dedicated key for encrypting saved cloud credentials. Generate with `openssl rand -hex 32`. Falls back to a separate derived key from `GMAIL_TOKEN_KEY`. Back up the chosen secret separately from the database. |
| `LLM_OLLAMA_ENDPOINT` | Ollama chat URL reachable by the backend. Compose defaults to `http://host.docker.internal:11434/api/chat`. Native builds default to `http://127.0.0.1:11434/api/chat`. |
| `LLM_PROTOCOL`, `LLM_ENDPOINT`, `LLM_MODEL`, `LLM_API_KEY` | Custom server configuration. Set protocol to `chat` or `ollama`, supply the endpoint and model ID, and set a key when required. Use HTTPS for remote inference. |
| `JOB_WORKERS`, `JOB_TIMEOUT_SECONDS` | Pool size and attempt deadline. Defaults are two workers and 120 seconds. |
| `APP_IMAGE` | Image reference for deploying a published build. Defaults to `follow-app:local`. |

Keep credentials, token keys, backups and database dumps private. Back up encryption keys separately from the database. The database contains private application text and email previews. Avoid sharing rendered Compose configuration.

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
npm ci --prefix frontend && npm run build --prefix frontend
npm ci --prefix agent && npm run check --prefix agent
(cd agent && npx --no-install playwright install --only-shell chromium)
node --test agent/tests/policy.test.ts agent/tests/classification-ui.test.ts
cmake --preset dev && cmake --build --preset dev --parallel 2
FOLLOW_BROWSER_TESTS=1 ctest --preset dev
```

CTest starts disposable databases and synthetic provider fixtures. The browser tests require Chromium and its system dependencies. Build the frontend first so the Gmail tests can load the dashboard.

Run the Docker release smoke test separately.

```bash
SMOKE_BROWSER=/usr/bin/firefox bash deploy/docker/smoke.sh
```

The release smoke test uses an isolated project and ephemeral port and verifies the compiled image, container user, database restart, persistence, and authenticated HTTPS ingress.

Set `SMOKE_BROWSER` to an installed Firefox or Chrome executable. The browser check uses Puppeteer Core from the clean frontend install and only runs against the temporary project. It checks an existing record and its history, separate pages, theme persistence, URL filters and mobile layout. Omitting the variable skips the browser portion locally. To validate an already built image, set `SMOKE_PREBUILT_IMAGE` to its local reference. The smoke test removes its randomly named project and volume on exit.

GitHub Actions verifies pull requests, main pushes and version tags. The image job requires the Chrome browser test and runs the authenticated ingress checks. Before publishing, a separate job checks the image archive against the SHA-256 digest from the image job. A `v*` tag publishes the tested Linux image to GHCR under its source commit SHA after all checks pass. Grant the workflow permission to write repository packages and restrict who may create release tags. No host credentials are required by CI.

To deploy a published build, check out its matching source revision for the migration files and Compose configuration. Back up the database, set `APP_IMAGE` to the published GHCR image reference (prefer its digest), authenticate to GHCR if the package is private, then run `docker compose pull app && docker compose up -d --no-build --wait`. Verify both health endpoints and a read-only application request. For rollback, use the previous image with its matching schema. Restore the pre-upgrade backup into a separate volume when the prior release cannot read the new schema.
