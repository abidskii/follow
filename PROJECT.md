# Job application tracker

Build a private, single-operator tracker. The operator can create, read, edit, and delete applications, inspect status history, search and filter records, and reconcile dashboard counts with the list. The first release uses one dataset and relies on the deployment boundary for access control. Bind to loopback by default and require authenticated HTTPS ingress for remote access. Keep PostgreSQL on the private container network.

## Architecture

Use a modular monolith with a C++23 Drogon backend, PostgreSQL 18, and a React and TypeScript frontend built with Vite and Tailwind CSS. Use CMake and Ninja for backend builds, GoogleTest and CTest for backend testing, and Docker Compose to start the database, one-shot migration service, and application. Start the application after migrations succeed. In production, Drogon serves the built SPA and the API on one origin. In development, Vite proxies /api to Drogon.

- Controllers decode HTTP requests, invoke services, and map typed errors to HTTP responses.
- Services enforce use-case rules and own transaction boundaries.
- Repositories bind SQL parameters and map rows into domain objects.
- Domain types model applications, statuses, and history independently of Drogon and PostgreSQL.
- Wire dependencies at startup. Use Drogon's asynchronous PostgreSQL client so database queries don't block HTTP event loops.
- Organize the UI around the list, editor, details and history, and dashboard. Use a shared API client for wire types and error decoding.

This structure keeps deployment simple and gives future workers a service boundary for status changes. Storing current status alongside history keeps list and dashboard queries straightforward. Update both within one transaction to maintain consistency.

## API and behavior

| Method and path | Contract |
| --- | --- |
| POST /api/v1/applications | Create an application and its initial history entry. Default to saved. Return 201 with the new resource. |
| GET /api/v1/applications | Support search via q, repeated status filters, sort and direction, and page and pageSize. Return items and total. Default to page 1, 25 items, and updatedAt descending. Cap pageSize at 100. Allow sorting by updatedAt, createdAt, companyName, or jobTitle, with ID as the final tie-breaker. |
| GET /api/v1/applications/{id} | Return application details and the current version. |
| PATCH /api/v1/applications/{id} | Require version in the JSON payload. Apply a partial edit and return the resulting resource. Append one history entry if status changes. |
| GET /api/v1/applications/{id}/history | Return entries in chronological order, breaking timestamp ties by history ID. |
| DELETE /api/v1/applications/{id} | Require version as a query parameter. Delete the application and its history. Return 204. |
| GET /api/v1/dashboard | Return the total number of records and counts for all seven current statuses, including zeros, from one aggregate query. |
| GET /health/live | Report process liveness. |
| GET /health/ready | Return 200 when the database is reachable and migrations are current, or 503 otherwise. |

Statuses are saved, applied, assessment, interview, rejected, offer, and withdrawn. Allow transitions between any two statuses so the operator can make corrections and record out-of-order updates.

Require trimmed, nonblank company names and job titles. Company name, title, and optional location are limited to 255 characters. Optional description is limited to 50,000 characters and rendered as plain text. Optional job URL is limited to 2,048 characters and must be an absolute HTTP or HTTPS URL. An omitted patch field keeps its value. Explicit null clears an optional field. Duplicate companies, titles, and URLs are allowed.

Search for a case-insensitive literal substring across company, title, location, and description. Escape wildcard characters in parameterized ILIKE patterns. Combine statuses with OR and combine the status filter with search using AND. Select ORDER BY expressions from a fixed allowlist. Keep list results and their total on the same database snapshot.

Send IDs as decimal strings and timestamps as UTC RFC 3339 values. Return a consistent JSON error envelope with a stable code, message, and field errors where applicable. Use 400 for invalid input, 404 for missing records, 409 for stale versions, and 500 for unexpected failures.

## Database schema

| Table | Columns and constraints |
| --- | --- |
| companies | id bigint identity primary key and required, trimmed, nonblank name varchar(255). |
| applications | id bigint generated always as identity primary key, required company_id foreign key referencing companies and required nonblank job_title varchar(255), nullable location varchar(255), description text and job_url varchar(2048), status text required and constrained to the seven values, version integer required and positive with default 1, and required created_at and updated_at timestamptz. |
| application_status_history | id bigint generated always as identity primary key, required application_id foreign key with ON DELETE CASCADE, nullable from_status, required to_status, and required changed_at timestamptz. Constrain both status columns to the same vocabulary and require a changed value when from_status is present. |
| schema_migrations | Migration version primary key, checksum, and application timestamp. The migration runner owns this table. |

Use a partial unique index on history application_id where from_status is null. The service writes that initial entry only during creation. Index applications on (updated_at, id) and (status, updated_at, id), and history on (application_id, changed_at, id). Start with literal substring search and consider trigram indexing if measurements show a need.

Create the record and initial status entry in one transaction. For an edit or delete, lock the application row before checking the version. For an effective edit, increment the version and set updated_at. Use the same timestamp for any history entry generated by that edit. A no-op edit leaves version, timestamp, and history intact. Roll back the entire write on failure.

## Repository layout

```text
PROJECT.md
ROADMAP.md
AGENTS.md
CMakeLists.txt
CMakePresets.json
compose.yaml
backend/
  src/
    app/
    controllers/
    services/
    repositories/
    domain/
  tests/
    unit/
    integration/
frontend/
  src/
    app/
    features/
    components/
    api/
db/
  migrations/
deploy/
  docker/
```

## Future automation

Add Gmail, classification, background processing, and notifications after the private tracker is stable. Future workers use the same application service for updates and record their provenance. Keep the C++ agent harness integration behind explicit commands and run browser interactions in a separate TypeScript and Playwright worker. Address authorization, idempotency, and submission recovery before enabling autonomous actions.
