#!/usr/bin/env bash
# Uses a fresh project, database volume, passwords and an ephemeral host port.
set -euo pipefail
report_failure() {
  echo "Smoke check failed at line $1" >&2
  if [[ ${GITHUB_ACTIONS:-} == true ]]; then
    echo "::error file=deploy/docker/smoke.sh,line=$1::Release smoke check failed during $stage"
  fi
}
stage=setup
trap 'report_failure "$LINENO"' ERR
cd "$(dirname "$0")/../.."
project="follow-smoke-$(openssl rand -hex 8)"
export POSTGRES_PASSWORD="$(openssl rand -hex 32)" APP_DB_PASSWORD="$(openssl rand -hex 32)"
export POSTGRES_USER=reject POSTGRES_DB=reject APP_HOST_PORT=0 APP_PUBLIC_ORIGIN=https://localhost:8443
export APP_IMAGE="${1:-$project:local}"
build_flag=--build
if [[ -n ${SMOKE_PREBUILT_IMAGE:-} ]]; then
  export APP_IMAGE="$SMOKE_PREBUILT_IMAGE"
  build_flag=--no-build
fi
unset GMAIL_TOKEN_KEY GMAIL_CLIENT_ID GMAIL_CLIENT_SECRET GMAIL_REDIRECT_URI
unset LLM_ENDPOINT LLM_API_KEY LLM_PROTOCOL LLM_MODEL JOB_WORKERS JOB_TIMEOUT_SECONDS
compose=(docker compose --env-file /dev/null -p "$project")
scratch=$(mktemp -d)
cleanup() {
  docker rm -f "$project-ingress" >/dev/null 2>&1 || true
  "${compose[@]}" down --volumes --remove-orphans >/dev/null
  rm -rf "$scratch"
}
trap cleanup EXIT
stage="image build and service startup"
"${compose[@]}" up -d "$build_flag" --wait
stage="container and API checks"
address=$("${compose[@]}" port app 8080)
[[ $address == 127.0.0.1:* ]]
base="http://$address"
curl -fsS -D "$scratch/headers" "$base/" | grep -q 'id="root"'
grep -qi '^cache-control: no-cache' "$scratch/headers"
app_id=$("${compose[@]}" ps -q app)
db_id=$("${compose[@]}" ps -q db)
test "$(docker inspect -f '{{.HostConfig.ReadonlyRootfs}}' "$app_id")" = true
test "$(docker inspect -f '{{len .HostConfig.PortBindings}}' "$db_id")" = 0
test "$(docker network inspect -f '{{.Internal}}' "${project}_database")" = true
test "$(docker inspect -f '{{len .NetworkSettings.Networks}}' "$db_id")" = 1
curl -fsS "$base/health/live" >/dev/null
test "$("${compose[@]}" exec -T app id -u)" = 65534
echo '{"command":"journal","id":"1"}' | "${compose[@]}" exec -T app follow_agent | python3 -c 'import json,sys; assert json.load(sys.stdin)=={"result":[]}'
row=$(curl -fsS -H 'Content-Type: application/json' -d '{"companyName":"Release fixture","jobTitle":"Engineer"}' "$base/api/v1/applications")
id=$(python3 -c 'import sys,json; print(json.load(sys.stdin)["id"])' <<< "$row")
stage="database outage and recovery"
"${compose[@]}" stop db
test "$(curl -s -o /dev/null -w '%{http_code}' "$base/health/ready")" = 503
curl -fsS "$base/health/live" >/dev/null
"${compose[@]}" start db
"${compose[@]}" restart app
base="http://$("${compose[@]}" port app 8080)"
curl -fsS --retry 20 --retry-all-errors --retry-delay 1 "$base/health/ready" >/dev/null
curl -fsS "$base/api/v1/applications/$id/history" | python3 -c 'import json,sys; assert json.load(sys.stdin)[0]["toStatus"]=="saved"'

if [[ -n ${SMOKE_BROWSER:-} ]]; then
  stage="browser checks"
  node frontend/tests/release.mjs "$base"
fi

# Verify the supplied ingress using a temporary local CA and synthetic login.
stage="authenticated HTTPS checks"
password=$(openssl rand -hex 24)
hash=$(printf '%s' "$password" | docker run --rm -i caddy:2-alpine caddy hash-password)
docker run -d --name "$project-ingress" --network "${project}_default" \
  -p 127.0.0.1::8443 -e TRACKER_HOST=localhost:8443 -e TRACKER_UPSTREAM=app:8080 \
  -e TRACKER_PASSWORD_HASH="$hash" -v "$PWD/deploy/ingress/Caddyfile:/etc/caddy/Caddyfile:ro" caddy:2-alpine >/dev/null
stage="Caddy port discovery"
port=$(docker port "$project-ingress" 8443/tcp)
[[ $port =~ ^127\.0\.0\.1:[0-9]+$ ]]
stage="Caddy certificate generation"
for _ in {1..30}; do
  if docker cp "$project-ingress:/data/caddy/pki/authorities/local/root.crt" "$scratch/root.crt" 2>/dev/null &&
    openssl x509 -in "$scratch/root.crt" -noout 2>/dev/null; then break; fi
  sleep 1
done
openssl x509 -in "$scratch/root.crt" -noout

# Caddy can create its CA before its listener and leaf certificate are ready.
# Retry transport failures only. An unexpected HTTP response must fail immediately.
stage="Caddy TLS startup"
https=(curl --noproxy '*' --connect-timeout 2 --max-time 5 --cacert "$scratch/root.crt" --connect-to "localhost:8443:$port")
"${https[@]}" --retry 15 --retry-all-errors --retry-delay 1 --retry-max-time 30 \
  -sS -o /dev/null https://localhost:8443/

check_status() {
  local expected="$1" path="$2" actual
  shift 2
  stage="HTTPS $path (expected $expected)"
  actual=$("${https[@]}" -sS -o /dev/null -w '%{http_code}' "$@" "https://localhost:8443$path") || return 1
  if [[ $actual != "$expected" ]]; then
    stage="HTTPS $path (expected $expected, got $actual)"
    echo "$stage" >&2
    return 1
  fi
}
for path in / /theme.js /health/ready /api/v1/applications /api/v1/gmail/jobs /api/v1/gmail/callback; do
  check_status 401 "$path"
done
check_status 200 /api/v1/dashboard -u "operator:$password"
check_status 401 /api/v1/dashboard -u operator:wrong
check_status 403 /api/v1/applications -u "operator:$password" -H 'Origin: https://other.invalid' \
  -H 'Content-Type: application/json' -d '{}'
echo "Authenticated HTTPS checks passed"
