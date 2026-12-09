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

- In CI, run clean builds, CTest unit and real PostgreSQL integration tests, frontend type checks and tests, and a Compose smoke test.
- Log request ID, route, status, and duration. Keep credentials and application content out of logs. Run the application container as an unprivileged user and check liveness and readiness independently.
- Verify loopback binding or authenticated HTTPS ingress, the migration sequence, persistence across restart, and recovery from a database backup. Release after those checks pass.

## 5. Analytics

**Complete.** Open Analytics from the dashboard header for lifetime submission counts, response and interview rates, and a monthly history chart. The chart switches between submissions, first responses, and first interviews for the current and preceding five UTC calendar months. Months without activity show zero.

`GET /api/v1/analytics` aggregates the status history of existing applications in one PostgreSQL query. Each application contributes once per milestone, on its earliest qualifying timestamp. Applied, assessment, interview, offer, or rejection establishes submission. Assessment, interview, offer, or rejection establishes a response. Interview requires a recorded interview status. A later withdrawal preserves earlier milestones. Deleting the application removes its contributions. Both lifetime rates divide by submitted applications and return null when the denominator is zero.

Reverified on December 8, 2026 with the development CMake build, both CTest cases, the PostgreSQL integration suite (`bash backend/tests/integration/database.sh`), a clean frontend install and production build with TypeScript checks, and a Firefox smoke flow. Integration cases cover direct entry into a later stage, repeated stages, milestones in different months, empty months, deletion, and the zero denominator. Firefox checked the chart after a status change and deletion and exercised the dashboard at mobile width.

## 6. Gmail integration

**Implemented.** Open Gmail on the dashboard to connect one mailbox, start a sync, inspect the ten most recent imports, or disconnect. The initial scan covers the whole mailbox, including spam and trash. It stores message and thread IDs, date, sender, subject, and the available preview. Subsequent syncs retrieve additions and deletions from Gmail history. Each page commits its messages and cursor together. The mailbox and message ID form a unique key. An expired history cursor triggers a new scan. Disconnecting revokes access and deletes local imports.

### Connect a mailbox

1. Enable the Gmail API in your Google Cloud project, configure OAuth consent for the Gmail read-only scope, and create a Web application OAuth client. If your consent screen is in testing, add your mailbox as a test user.
2. Register the exact redirect URI. For the default Compose stack use `http://127.0.0.1:8080/api/v1/gmail/callback`. Use the same host when opening the dashboard.
3. Set `GMAIL_CLIENT_ID`, `GMAIL_CLIENT_SECRET`, `GMAIL_REDIRECT_URI`, and `GMAIL_TOKEN_KEY` in the environment or private Compose `.env`. Generate the key once with `openssl rand -hex 32`. Preserve it across restarts and database restores. The server encrypts refresh tokens with libsodium and keeps access tokens in memory.
4. Run `docker compose up --build --wait`, select **Connect Gmail**, grant read-only access, then select **Sync Gmail**. Keep the page open while syncing. A later sync resumes from the last committed page.

Native builds require libcurl and libsodium development packages and pkg-config. CTest exercises the OAuth handoff, encrypted storage, revocation, incremental retrieval, replay, concurrent sync exclusion and stale history recovery using synthetic Google responses and disposable PostgreSQL. Live consent requires the operator's Google credentials. [Google OAuth web server guide](https://developers.google.com/identity/protocols/oauth2/web-server) · [Gmail synchronization guide](https://developers.google.com/workspace/gmail/api/guides/sync)

## 7. Add automation incrementally

- Add PostgreSQL-backed background jobs with bounded concurrency, leases, retry limits, and idempotency. Test duplicate claims and recovery after worker interruption.
- Evaluate LLM classifications as proposed updates before enabling automatic updates. Apply changes through the application service and record their provenance. Deliver WebSocket notifications after commit.
- Integrate the general-purpose C++ agent harness through explicit application commands. Use a separate TypeScript and Playwright worker for browser interactions. Start with discovery and application drafts, then add human-reviewed submissions.
- Enable autonomous submissions only for explicitly authorized destinations and actions. Maintain a submission journal and duplicate protection. Reconcile uncertain submission outcomes before retrying.
