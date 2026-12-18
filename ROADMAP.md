# Implementation roadmap

## 1. Establish the build and runtime

**Complete.**

Phase 1 initializes the C++23 Drogon API, CMake and GoogleTest, the React and TypeScript frontend with Vite and Tailwind, and PostgreSQL 18.7 with Docker Compose. The development preset uses GCC and Ninja. The container builds use GCC 14.3.0 and Node 24.14.1 on Debian Trixie. CMake fetches the pinned Drogon 1.9.14 revision and enables PostgreSQL support.

Compose persists database data in a named volume and waits for the one-shot migration service to create the migration ledger before starting the app. The app serves the frontend and health endpoints from one origin. Liveness checks the HTTP process. Readiness checks that PostgreSQL can answer an asynchronous query against the ledger. The numbered migration runner, separate database roles, and application schema belong to Phase 2.

### Run the stack

Set `POSTGRES_PASSWORD` and `APP_DB_PASSWORD` in the environment or in a local, Git-ignored `.env` file. Keep the same password when restarting an existing database volume. PostgreSQL stays on the Compose network and the app is published at `127.0.0.1:8080` by default.

```sh
docker compose up --build --wait
curl --fail http://127.0.0.1:8080/health/live
curl --fail http://127.0.0.1:8080/health/ready
```

Open `http://127.0.0.1:8080` for the built frontend, or run `npm run dev --prefix frontend` for Vite on port 5173. Vite forwards `/api` to the backend on port 8080.

### Build and test locally

Install GCC with C++23 support, CMake 3.25 or later, Ninja, Git, PostgreSQL client headers, OpenSSL, JsonCpp, libuuid and zlib development libraries, GoogleTest, and Node 24. Follow the Compose instructions for a complete local stack. For a native backend against a local PostgreSQL instance, set the standard libpq `PG*` connection variables, apply migrations with `sh db/migrations/run.sh`, and run `build/dev/reject_api` from the repository root.

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
npm ci --prefix frontend
npm run build --prefix frontend
```

### Verification

- The native development build passed both GoogleTest cases through CTest. The frontend passed a clean dependency install, TypeScript checking, and the Vite production build.
- Against an isolated PostgreSQL instance, readiness returned 503 before bootstrap and during a database outage, then returned 200 after bootstrap and after restart. Liveness stayed at 200 during the outage. Reapplying the bootstrap succeeded, the built frontend and its JavaScript were served, and the Vite development proxy reached the backend.
- The Compose release image built and started with PostgreSQL 18.7. The migration service exited successfully and the app became healthy. HTTP checks confirmed the frontend HTML and assets, readiness on the published loopback port, and the expected readiness and liveness behavior across a PostgreSQL stop and restart.

## 2. Implement persistence and CRUD

**Complete.** The application API supports creation, paginated search, detail and history reads, partial updates, and version-checked deletion. After building the dev preset, run `bash backend/tests/integration/database.sh` to verify the HTTP lifecycle, concurrent edits, filtering, and pagination against an isolated PostgreSQL database. The suite requires Python 3.

- Add numbered forward SQL migrations. Run each migration transactionally under a runner lock and record its checksum. Use separate migration and runtime database roles with least-privilege runtime grants.
- Implement domain models, repositories, services, and the CRUD and history routes described in PROJECT.md. Bind SQL values and lock rows before enforcing write versions.
- Add GoogleTest coverage for validation and status behavior. Against real PostgreSQL, verify migration replay, persistence, transaction rollback, no-op edits, competing writes from the same version, and cascading deletion.
- This milestone passes when the API can complete the full application lifecycle and every recorded status change agrees with application state.

### Phase 2 database delivery

The database milestone is implemented. Migration 001 normalizes company names into companies and links applications by company_id. Duplicate names and repeated applications are permitted. Foreign keys, bounded fields, seven allowed statuses, a unique initial history entry, and indexes support company lookups, filtered lists, and chronological history. The application service writes status changes and history in one transaction.

Set APP_DB_PASSWORD alongside POSTGRES_PASSWORD for Compose. Reserve reject_runtime for the application login and use a different POSTGRES_USER for migrations. For native setup run `sh db/migrations/run.sh` instead of applying bootstrap.sql alone. The runner serializes migrations, verifies the recorded SHA-256 checksum on replay, and commits schema changes with the ledger entry. Compose provisions runtime grants after migration. Run `bash backend/tests/integration/database.sh` as a non-root user with PostgreSQL server tools on PATH for an isolated database test.

Verification passed against an isolated PostgreSQL cluster, including concurrent migration replay, checksum mismatch rejection, runtime grants, invalid statuses, initial-history uniqueness, and cascade deletion. Both backend CTest cases passed.

## 3. Ship the tracker UI and dashboard

**Complete.** The responsive React and TypeScript dashboard is served at `/`. Select one or more status tiles to filter the application list. Search, filters, sort order, and pagination are stored in the URL. Open a job title to see details and chronological history, edit the record, or confirm deletion.

The dashboard reads global totals from `GET /api/v1/dashboard`. One PostgreSQL aggregate supplies the total and all seven status counts, including zeros. Edits and deletes use the version from the detail view. After a conflicting edit, the operator can review the current values, keep their draft changes, and explicitly save against the reviewed version.

Verification passed with a clean frontend dependency install, TypeScript checks, the Vite production build, the CMake development build, CTest, and the PostgreSQL integration suite. A Firefox smoke test against the built app covered creation, conflict reconciliation, status history, literal wildcard search combined with a status filter, URL state after reload, empty results, mobile layout, confirmed deletion, and updated dashboard counts.

- Implement list search, filtering, sorting, and pagination with URL-backed state. Add create and edit forms, detail and status history, delete confirmation, and dashboard counts.
- Handle loading, empty results, validation errors, and stale edits. Preserve unsaved edits when displaying a stale-write error so the operator can reconcile them.
- Cover deterministic sorting and pagination, literal wildcard search, combined filters, and zero counts. Run a browser smoke flow covering create, status change, history, search, dashboard reconciliation, and delete.

## 4. Prepare the private release

Release implementation and verification are recorded under phase 9.

- In CI, run clean builds, CTest unit and real PostgreSQL integration tests, frontend type checks and tests, and a Compose smoke test.
- Log request ID, route, status, and duration. Keep credentials and application content out of logs. Run the application container as an unprivileged user and check liveness and readiness independently.
- Verify loopback binding or authenticated HTTPS ingress, the migration sequence, persistence across restart, and recovery from a database backup. Release after those checks pass.

## 5. Analytics

**Complete.** Open the separate Analytics page from the main navigation for lifetime submission counts, response and interview rates, and a monthly history chart. The chart switches between submissions, first responses, and first interviews for the current and preceding five UTC calendar months. Months without activity show zero.

`GET /api/v1/analytics` aggregates the status history of existing applications in one PostgreSQL query. Each application contributes once per milestone, on its earliest qualifying timestamp. Applied, assessment, interview, offer, or rejection establishes submission. Assessment, interview, offer, or rejection establishes a response. Interview requires a recorded interview status. A later withdrawal preserves earlier milestones. Deleting the application removes its contributions. Both lifetime rates divide by submitted applications and return null when the denominator is zero.

Reverified on December 8, 2026 with the development CMake build, both CTest cases, the PostgreSQL integration suite (`bash backend/tests/integration/database.sh`), a clean frontend install and production build with TypeScript checks, and a Firefox smoke flow. Integration cases cover direct entry into a later stage, repeated stages, milestones in different months, empty months, deletion, and the zero denominator. Firefox checked the chart after a status change and deletion and exercised the dashboard at mobile width.

## 6. Gmail integration

**Implemented.** Select Gmail in the main navigation to connect one mailbox, start a sync, browse classified Inbox emails, or disconnect. Only messages in Inbox are imported. Spam, Trash and archived mail are excluded. Migration 005 resets the old mailbox checkpoint and hides unverified imports. Run Sync Gmail after upgrading. The full scan preserves matches for existing Inbox messages and removes other local imports and their classifications without changing Gmail or applications. New imports store the message ID and received date under the connected mailbox. Subsequent syncs track additions, deletions and changes to Inbox, Spam and Trash labels. Each page commits its messages and cursor together. The mailbox and message ID form a unique key. An expired history cursor triggers a new scan. Disconnecting revokes access and deletes local imports.

### Connect a mailbox

1. Enable the Gmail API in your Google Cloud project, configure OAuth consent for the Gmail read-only scope, and create a Web application OAuth client. If your consent screen is in testing, add your mailbox as a test user.
2. Register the exact redirect URI. For the default Compose stack use `http://127.0.0.1:8080/api/v1/gmail/callback`. Use the same host when opening the dashboard.
3. Set `GMAIL_CLIENT_ID`, `GMAIL_CLIENT_SECRET`, `GMAIL_REDIRECT_URI`, and `GMAIL_TOKEN_KEY` in the environment or private Compose `.env`. Generate the key once with `openssl rand -hex 32`. Preserve it across restarts and database restores. The server encrypts refresh tokens with libsodium and keeps access tokens in memory.
4. Run `docker compose up --build --wait`, select **Connect Gmail**, grant read-only access, then select **Sync Gmail**. The API processes queued sync pages after the browser closes. A later attempt resumes from the last committed page.

Native builds require libcurl and libsodium development packages and pkg-config. CTest exercises the OAuth handoff, encrypted storage, revocation, incremental retrieval, replay, concurrent sync exclusion and stale history recovery using synthetic Google responses and disposable PostgreSQL. Live consent requires the operator's Google credentials. [Google OAuth web server guide](https://developers.google.com/identity/protocols/oauth2/web-server) · [Gmail synchronization guide](https://developers.google.com/workspace/gmail/api/guides/sync)

## 7. LLM email classification

**Implemented.** Open **Gmail → Email classification** to start or manage classification. **Back to Gmail** returns to classified messages and review decisions. **Classify next email** sends the newest unclassified import’s sender, subject, and preview to the configured model. **Classify all** considers all pending Inbox imports. Both commands apply the local pre-filter before sending these fields to the configured provider. Unrelated and sensitive messages may still pass the filter. Run it only if you trust the configured provider with those previews and accept any usage charges. Syncing alone never triggers classification. The C++ client supports Chat Completions-compatible endpoints and Ollama chat endpoints.

**Gmail → AI settings** works before connecting Gmail. Choose Ollama, Groq, OpenAI, Google Gemini or OpenRouter and enter the exact model ID. Use a model that supports structured JSON replies. Test connection sends a synthetic classification prompt and validates its response without saving. Cloud tests can incur charges. Saving changes applies to email classification and agent drafts immediately. Finish or cancel any active classification first. Saving does not start a job.

**Classified emails** lists one job-related or linked message per row, newest first. It shows the job title, company, email update, status and date received. Linked rows use current tracker details. Other rows show the extracted job information and review decision. The table omits sender, subject and preview. Click a row or activate its job title with Enter to read the message on a separate page. **Back to classified emails** returns to the same page of results. Reviewers can still see email details under **Needs review**. The paged endpoint `GET /api/v1/gmail/classified?page=1` refreshes as the batch progresses and after a review.

`GET /api/v1/gmail/email?id=<message-id>` checks the local classification before fetching the message with read-only Gmail access. Follow displays inline plain text, or extracts text from HTML without loading remote images. The full body is never written to the database or sent to the model. If the body is unavailable, the page labels the saved preview and offers **Open in Gmail** for original formatting and attachments. A removed message or a message outside the Inbox returns 404 when detected.

Migration 011 adds Groq to the provider list. Select **Groq** to prefill `openai/gpt-oss-20b` or enter another compatible model ID. Use a [Groq API key](https://console.groq.com/keys). Follow uses Groq’s Chat Completions endpoint for this preset, including models whose IDs start with `openai/`.

Migration 010 adds **Gmail → AI settings → Email pre-filter**. The C++ rules check the sender, subject and preview for recruiting platforms and English or French hiring terms. These signals take priority over unrelated subjects.

- **Balanced** is the default. Skip clear subject patterns for receipts, deliveries, security notices, bank statements, promotions and social updates. Forward ambiguous cases.
- **Strict** only forwards messages with a hiring signal. This can miss hiring updates with unfamiliar wording.
- **Off** forwards every pending message.

Migration 012 clears local previews, sender, subject and thread IDs for pending, skipped, unrelated and uncertain mail. It preserves job-related and manually linked messages. Classification fetches pending previews into memory from the connected Gmail Inbox and saves them only for job-related results. An exclusion marker prevents reprocessing discarded messages. Batch totals still include excluded messages. Settings changes affect pending mail only.

Migration 009 stores a single operator preference. A cloud key is encrypted with a provider-specific key derived from `LLM_SETTINGS_KEY` or, if unset, `GMAIL_TOKEN_KEY`. Use a 32-byte hex secret generated by `openssl rand -hex 32`. Keep the same secret across restores or re-enter the API key. A blank key keeps the existing credential for the same provider. Switching providers replaces the saved credential. Restore server defaults removes the saved preference and key. Only the model ID, provider and configuration flags are returned to the browser.

The Ollama preset uses `LLM_OLLAMA_ENDPOINT`. In Compose the host gateway must be able to reach Ollama. A service listening only on host loopback cannot accept that connection. Keep the endpoint private. The custom provider option uses a server-defined endpoint and credentials so the browser cannot redirect requests to arbitrary hosts. For a custom provider or fallback defaults, set these values in the app environment or Compose `.env`, then run `docker compose up --build -d --wait`.

| Variable | Value |
| --- | --- |
| `LLM_PROTOCOL` | `chat` (default) or `ollama` |
| `LLM_ENDPOINT` | Full URL reachable from the API process, including the path, typically `/v1/chat/completions` or `/api/chat`. Use HTTPS for a remote provider. Inside Compose, loopback addresses refer to the app container. |
| `LLM_MODEL` | The model identifier served by the endpoint. Choose a model supporting JSON output. |
| `LLM_API_KEY` | Bearer credential if required by the endpoint. |

The server validates the model’s JSON category, company, title, and confidence flag. A confident job-related message links automatically only when the company and role appear in the email data and identify exactly one application by case-insensitive exact match. Unrelated and uncertain categories are discarded. Job-related emails with ambiguous, incomplete or low-confidence matches appear in **Needs review**. Search existing applications to link a message or dismiss it. Classification and review record associations without modifying application status or its history.

Migration 003 stores one result per mailbox and message, with the model identifier and extracted fields. A deleted import removes its result. A deleted application returns its linked emails to review. Provider failures roll back the classification attempt so the message can be retried.

Verified with the CMake development build, CTest, frontend type checking, and the Vite production build. The PostgreSQL integration suite exercises both wire protocols with a local synthetic model endpoint, malformed output and retry, unique and ambiguous matches, low-confidence results, manual linking and dismissal, and repeated review attempts. Live-model accuracy on a personal mailbox has not been evaluated.

## 8. Background processing

**Implemented.** Sync Gmail, Classify next email and Classify all enqueue PostgreSQL jobs. The dashboard polls for the latest state of each kind and can be closed while workers run. A single classification request pins one mailbox and message. A sync job processes one checkpointed page per attempt and queues its next page after one second. Disconnecting removes the mailbox’s jobs.

The queue endpoints are `POST /api/v1/gmail/queue-sync`, `POST /api/v1/gmail/queue-classify` and `POST /api/v1/gmail/queue-classify-all` with an empty JSON object. They return HTTP 202 with the job ID and state. Repeated submissions share the same active job. A single and batch classification cannot run concurrently. `GET /api/v1/gmail/jobs` returns the latest job per kind. The existing single-page and single-message endpoints retain their synchronous contracts.

**Classification activity** follows single emails and batches. The page polls `GET /api/v1/gmail/jobs?activity=private` every half second during active processing. The optional sender and subject switch uses `activity=reveal` and resets when leaving the page. Unclassified messages may be unrelated. The default jobs response excludes activity entirely. Completed results report the decision, model, HTTP status and timing where available. Expand a row to inspect validated model fields. Discarded mail retains only the category and confidence from the model response. Filtered mail makes no model request.

The worker keeps at most ten attempts in memory for the latest classification job. A new job, disconnect or process restart clears that history. The database still tracks batch progress. Fast steps may complete between polls. This view assumes the worker and API share one process.

Migration 008 snapshots pending message IDs in newest-first order. Each successful attempt commits one result and its progress together. The Gmail progress bar uses processed / total and shows remaining, job-related, unrelated, uncertain and skipped counts. Unavailable emails were removed, hidden or already classified by the time they came up. Later imports wait for the next batch. Review decisions and model categories are independent.

Use **Pause** to stop after the current email, **Resume** to continue, or **Cancel** to stop a batch. A request already sent to the provider cannot be recalled. Completed results survive cancellation, failures and restarts. Run **Classify all** again to pick up the remaining imports. The control endpoint accepts `POST /api/v1/gmail/classification-control` with a JSON body such as `{"id":"42","action":"pause"}`. Supported actions are `pause`, `resume` and `cancel`.

Migration 006 adds progress counters and queue time. The Gmail page shows an indeterminate bar, elapsed time and counts from the latest sync. The navigation spinner stays visible during an active sync. The jobs endpoint reports `processed` (Inbox messages checked, including known messages), `imported` (new local imports) and `elapsedSeconds` (including queue time and retries, null for legacy completed jobs). Counters update with each committed page. The same message can be checked again during history catch-up.

Migration 004 stores job state, attempt count, lease expiry, and claim generation. Workers claim eligible rows using PostgreSQL row locks and SKIP LOCKED. Generation checks prevent a replaced worker from finishing another worker’s claim. Execution is at least once. Replays use the Gmail checkpoint and the unique classification for the pinned message. A crash after an external request can repeat that request.

| Setting | Default | Behavior |
| --- | --- | --- |
| `JOB_WORKERS` | 2 | Worker threads per API process, allowed range 1–8. One active job per kind across the database. |
| `JOB_TIMEOUT_SECONDS` | 120 | Deadline per page or classification attempt, allowed range 1–900. Leases expire five seconds after that deadline. |

Follow spaces Groq requests 6.1 seconds apart per process. Other background requests use 250 ms for Gmail and one second for other models. If Gmail or an AI provider returns HTTP 429 during queued classification, the worker pauses the single email or batch without advancing it. An in-app notice appears on every tab. The jobs endpoint returns `retryAfter` in seconds while rate limited, based on the provider’s `Retry-After` header or a 60-second fallback. Resume stays disabled during the wait. The pause survives restarts and requires manual resume or cancellation.

Other transient failures retry after two and four seconds and reach a terminal failure on the third attempt. Configuration and permission errors fail immediately. Shutdown signals all workers, interrupts provider transfers, releases interrupted work for retry, and joins the threads.

The PostgreSQL integration suite uses concurrent clients, four worker threads, and a delayed local model. It checks duplicate submissions, recovery after SIGKILL, bounded retries on timeout, SIGTERM and restart, provider spacing, and classification counts after replay.

## 9. Production readiness

**Phase 9 review, December 15, 2026.** Retained the private single-operator model. The release now verifies the numbered migration checksums at readiness, rejects inherited runtime-role privileges and bounds HTTP queues and idle transactions. PostgreSQL and migrations use a dedicated internal network. The release workflow exercises the compiled frontend and checks the image archive digest before publication. See the [operator runbook](README.md) for rollout, overload and recovery procedures.

The private deployment uses a loopback backend with an authenticated Caddy HTTPS ingress for remote operators. The API rejects unexpected hosts and cross-origin browser writes, returns private API responses with no-store headers, and logs request IDs, route patterns, status, and duration. Compose runs the API with a read-only filesystem, limited memory and processes, dropped capabilities, and a shutdown grace period.

The runtime role provisioning checks for privileged roles and sets SQL timeouts. Readiness verifies the full expected migration sequence. Database integration tests exercise transaction rollback on a history-write failure, migration compatibility, runtime privilege checks, and custom-format backup recovery into a fresh database.

GitHub Actions builds and tests pull requests and main pushes. Version tags run the same checks and publish the smoke-tested image to GHCR under the source commit SHA. Deployment uses the matching migration revision. The operator runbook includes installation, authentication, secrets, monitoring, backup and recovery, release and rollback. [Production runbook](README.md)

The December 15 review passed the dev preset build, all three CTest entries, clean npm install and production build, actionlint, and isolated Compose checks with PostgreSQL, Firefox and Caddy. Tests covered checksum drift, role membership, a saturated application queue, health during an outage, OAuth cookie attributes, rejected writes, rollback, backup restore, authenticated ingress, navigation and theme persistence. The hosted Chrome run and registry publication are separate CI steps.

Local verification on December 10, 2026 covered the CMake development build and all CTest entries, a clean frontend install and production build, and the Docker release build. The isolated image smoke test confirmed loopback binding, UID 65534, separate readiness and liveness during a database outage, persistent history after restart, and HTTPS ingress requiring operator credentials on the dashboard, API, and OAuth callback. The hosted Actions run and GHCR publication require a repository push and release tag.

## 10. AI harness integration

Implemented the operator-driven harness. A C++23 command engine limits tools and calls per run. The separate TypeScript and Playwright worker handles permitted static job listings and forms. Discovery saves new jobs through the tracker service. Optional model drafts and offline form preparation leave submission to the operator.

Every submission requires a fresh review ticket, unchanged answers, page and tracker version, site permission and an explicitly approved endpoint. Migration 007 records reservations before dispatch and blocks duplicate attempts by application or job URL. Confirmed receipts or manual reconciliation update the journal and matching tracker history atomically. Uncertain outcomes require external verification before retrying.

The [operator guide](agent/README.md) covers setup, supported websites, privacy, approval, recovery and tests. Coverage includes tool limits, synthetic model output, PostgreSQL rollback, stale approvals, concurrent recovery, interrupted requests and restore.

Local verification on December 16, 2026 passed the dev build, four CTest entries with the Chromium tracker workflow enabled, TypeScript checks, both worker policy tests and the isolated Docker smoke test with Firefox and Caddy. Submission testing used a synthetic loopback destination.

Unattended submissions remain disabled. Gmail classification accuracy evaluation, automatic status changes from email and WebSocket notifications remain separate pending work.
