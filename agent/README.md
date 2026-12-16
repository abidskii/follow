# Follow agent

Run the CLI from the repository root as the trusted tracker operator. The Node process launches one C++ command over private standard input and output. C++ selects the allowed tools and limits calls. The worker handles network and browser access. Model output and website text have no command privileges. There is no public agent endpoint or scheduled submission.

## Install

Back up an existing database using the [runbook](../README.md). Rebuild with the matching migration files. Compose installs migration 007 and the new runtime grants. Install Node 24 and Chromium for Playwright on the operator machine.

```sh
docker compose up --build -d --wait
npm ci --prefix agent
(cd agent && npx --no-install playwright install chromium --only-shell)
umask 077
mkdir -p agent/.private
```

The default launcher uses `docker compose exec -T app follow_agent`. For a native dev build set `FOLLOW_AGENT_BIN="$PWD/build/dev/follow_agent"` in the environment and supply the runtime libpq connection settings and optional LLM configuration there. Run migrations and provision the runtime role first. Protect the operator account and its database, Docker and model access. Use a private terminal. Keep facts, answers and review output out of logs and version control. The directory above is ignored by Git.

## Discover and prepare

Check the site's terms and obtain permission for automated reading first. The URLs below are placeholders. Set the exact listing URL and narrowest allowed job directory on the same origin. Run one command at a time and observe the site's rate limits between invocations.

```sh
export FOLLOW_READ_ALLOWED=yes
export FOLLOW_SOURCE=https://jobs.example.invalid/list
export FOLLOW_JOB_PREFIX=https://jobs.example.invalid/jobs/
node agent/src/cli.ts discover
```

Discovery accepts a static HTML page with up to 20 JSON-LD JobPosting entries containing title, hiringOrganization.name, absolute url and optional description. It returns newly saved tracker IDs. Matching job URLs are skipped. Open a saved job in the dashboard, check its details and refresh after CLI writes. Manually saved jobs with an approved URL work too.

Optionally create a plain text file of verified experience in `agent/.private/facts.txt`. Replace 42 with the tracker ID. The following command sends those facts, company, role and job description to the configured LLM provider. Only use a provider you trust with that information. Review the result for accuracy.

```sh
node agent/src/cli.ts draft 42 --use-model < agent/.private/facts.txt
```

Create `agent/.private/answers.json` with exactly these three fields. Write the letter yourself or copy your edited draft.

```json
{"name":"Example Applicant","email":"example@example.invalid","coverLetter":"Reviewed letter"}
```

```sh
node agent/src/cli.ts prepare 42 < agent/.private/answers.json
```

Preparation reads the job page and fills a local, offline copy in Chromium. It sends no answers to the site. Review the job page, employer, destination, answers, ID and version. The output includes a single-use review ticket valid for 30 minutes. Changes to the answers, page contents, destination or tracker version require fresh review. The journal retains URLs, IDs, timestamps, state, ticket and a fingerprint. It omits raw answers and candidate facts. Treat journal data and backups as private.

## Approve once

Proceed only with explicit site permission for automated submission and a compatible endpoint. Verify the destination independently. Set TICKET to the reviewed UUID. This command authorizes a single POST.

```sh
TICKET='replace-with-reviewed-uuid'
FOLLOW_SUBMIT_ALLOWED=yes FOLLOW_SUBMIT_URL=https://jobs.example.invalid/apply/1 \
  node agent/src/cli.ts submit 42 --approve "$TICKET" < agent/.private/answers.json
```

The server must accept URL-encoded fields, honor the ticket as an Idempotency-Key and return HTTP 200 with application/json containing `{"accepted":true,"ticket":"<same UUID>"}`. A confirmed submission updates the matching saved row to applied with history. If the row was edited or deleted during the request, reconcile the tracker manually. Protection covers the same tracker ID or exact job URL within this database. Check for alternate URLs and applications submitted outside Follow yourself.

## Recover an interruption

```sh
node agent/src/cli.ts journal 42
```

The journal returns up to 50 entries with uncertain outcomes first. Follow commits an uncertain reservation before dispatch. A crash, timeout or unexpected receipt can leave this state even if the site accepted the form. There is no automatic retry. Stop outstanding processes and confirm the outcome with the destination using the ticket. If still unsure, leave the reservation in place. Use exactly one of the following commands with the affected ticket after verification.

```sh
# Confirmed accepted
node agent/src/cli.ts resolve 42 submitted "$TICKET"
# Confirmed never accepted and no request still pending
node agent/src/cli.ts resolve 42 not_sent "$TICKET"
```

Resolution records an operator decision without contacting the site. After not_sent, prepare and approve a fresh ticket. Restoring an older backup can lose recent reservations. Reconcile external activity since the backup before resuming.

## Website compatibility

Use HTTPS. Plain HTTP on 127.0.0.1 supports local tests. The worker identifies itself as FollowAgent and requires a readable robots.txt with user-agent rules. It checks listing, job and form paths, waits at least one second between site requests within a command and declines delays over 15 seconds. Redirects, denied paths, Retry-After, X-Robots-Tag, detected challenges, credentials in URLs, query strings and fragments are unsupported. Requests have a 10-second timeout and a 1 MiB response cap. The C++ command expires after 120 seconds.

Only simple static POST forms with a same-origin action, visible text input named name, email input named email, textarea named coverLetter and one unnamed submit button with explicit type are supported. Scripts cannot execute in the offline browser. Use the site's manual flow for login, consent, uploads, hidden fields, JavaScript forms or challenges. Automated checks cannot determine all terms or grant permission.

## Verify locally

After the dev preset build and browser installation, run these checks. The integrated test uses CTest's disposable PostgreSQL database and a synthetic loopback site.

```sh
npm ci --prefix frontend
npm run build --prefix frontend
npm run check --prefix agent
node --test agent/tests/policy.test.ts
FOLLOW_BROWSER_TESTS=1 ctest --preset dev
```
