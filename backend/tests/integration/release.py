"""Private deployment boundaries, transaction rollback, and diagnostics."""
import concurrent.futures
import json
import secrets
import os
import socket
import subprocess
import tempfile
import time
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

with socket.socket() as listener:
    listener.bind(("127.0.0.1", 0))
    port = listener.getsockname()[1]
base = f"http://127.0.0.1:{port}"
env = dict(os.environ, PGUSER="reject_runtime", APP_PORT=str(port),
           APP_PUBLIC_ORIGIN="https://tracker.example.invalid",
           GMAIL_CLIENT_ID="fixture", GMAIL_CLIENT_SECRET="fixture-secret",
           GMAIL_REDIRECT_URI="https://tracker.example.invalid/api/v1/gmail/callback",
           GMAIL_TOKEN_KEY=secrets.token_hex(32))


def request(path, data=None, method=None, headers=None, status=200):
    req = Request(base + path, method=method, headers={"Content-Type": "application/json", **(headers or {})},
                  data=None if data is None else json.dumps(data).encode())
    try:
        response = urlopen(req, timeout=5)
    except HTTPError as exc:
        response = exc
    with response:
        assert response.status == status, (path, response.status)
        return response.headers, response.read()


def sql(statement):
    subprocess.run(["psql", "-Xq", "-v", "ON_ERROR_STOP=1", "-c", statement], check=True)


def check_backpressure():
    # Hold just the synthetic applications table. The four workers and their
    # backlog fill while liveness and readiness remain independently usable.
    def dashboard():
        try:
            with urlopen(base + "/api/v1/dashboard", timeout=10) as response:
                return response.status
        except HTTPError as response:
            with response:
                assert response.code == 503
                assert response.headers["Retry-After"] == "1"
                assert json.load(response)["error"]["code"] == "busy"
                return response.code

    with concurrent.futures.ThreadPoolExecutor(max_workers=40) as pool:
        with subprocess.Popen(["psql", "-XAtq", "-v", "ON_ERROR_STOP=1"],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as lock:
            lock.stdin.write("BEGIN; LOCK TABLE applications IN ACCESS EXCLUSIVE MODE; SELECT 1;\n")
            lock.stdin.flush()
            assert lock.stdout.readline().strip() == "1"
            try:
                reads = [pool.submit(dashboard) for _ in range(40)]
                done, _ = concurrent.futures.wait(reads, timeout=3,
                                                 return_when=concurrent.futures.FIRST_COMPLETED)
                assert done and all(task.result() == 503 for task in done)
                request("/health/live")
                request("/health/ready")
            finally:
                lock.communicate("ROLLBACK;\n", timeout=5)
        assert {task.result() for task in reads} == {200, 503}
    request("/api/v1/dashboard")


with tempfile.TemporaryFile() as log:
    app = subprocess.Popen([env["TEST_API_BINARY"]], env=env, stdout=log, stderr=log)
    try:
        for _ in range(100):
            try:
                request("/health/ready")
                break
            except URLError:
                time.sleep(.05)
        check_backpressure()
        request("/api/v1/dashboard", headers={"Host": "untrusted.invalid"}, status=403)
        request("/api/v1/applications", {}, headers={"Origin": "https://untrusted.invalid"}, status=403)
        public = {"Host": "tracker.example.invalid", "Origin": env["APP_PUBLIC_ORIGIN"]}
        request("/api/v1/gmail/queue-sync", {}, headers={**public, "Sec-Fetch-Site": "cross-site"}, status=403)
        request("/api/v1/gmail/connect", {}, headers={**public, "Origin": "null"}, status=403)
        oauth_headers, consent = request("/api/v1/gmail/connect", {}, headers=public)
        cookie = oauth_headers["Set-Cookie"].lower()
        for attribute in ("secure", "httponly", "samesite=lax", "path=/api/v1/gmail/callback"):
            assert attribute in cookie
        assert b"fixture-secret" not in consent
        request("/api/v1/gmail/callback?code=private-code-marker&state=invalid", headers=public, status=400)
        headers, _ = request("/api/v1/applications?q=private-query-marker")
        assert headers["Cache-Control"] == "no-store"
        assert headers["X-Content-Type-Options"] == "nosniff"
        assert headers["Cross-Origin-Resource-Policy"] == "same-origin"
        assert "frame-ancestors 'none'" in headers["Content-Security-Policy"]
        assert headers["Referrer-Policy"] == "no-referrer"
        first_id = headers["X-Request-ID"]
        fields = {"companyName": "Release fixture", "jobTitle": "private-title-marker"}
        headers, body = request("/api/v1/applications", fields, headers={
            "Host": "tracker.example.invalid", "Origin": env["APP_PUBLIC_ORIGIN"]}, status=201)
        assert headers["X-Request-ID"] and headers["X-Request-ID"] != first_id
        row = json.loads(body)
        path = "/api/v1/applications/" + row["id"]
        _, before = request(path + "/history")
        request(path, {"version": row["version"], "status": "offer"}, method="PATCH",
                headers={**public, "Origin": "https://other.invalid"}, status=403)
        request(path + "?version=1", method="DELETE", headers={"Sec-Fetch-Site": "cross-site"}, status=403)
        assert json.loads(request(path)[1]) == row
        sql("ALTER TABLE application_status_history ADD CONSTRAINT release_fixture_failure CHECK (to_status <> 'interview') NOT VALID")
        _, error = request(path, {"version": row["version"], "status": "interview"}, method="PATCH", status=500)
        assert b"release_fixture_failure" not in error
        assert json.loads(request(path)[1]) == row
        assert request(path + "/history")[1] == before
        sql("ALTER TABLE application_status_history DROP CONSTRAINT release_fixture_failure")
        sql("UPDATE schema_migrations SET checksum = 'x' || checksum WHERE version=6")
        request("/health/ready", status=503)
        request("/health/live")
        sql("UPDATE schema_migrations SET checksum = substr(checksum, 2) WHERE version=6")
        request("/health/ready")
        sql("INSERT INTO schema_migrations(version,checksum) VALUES (999,'fixture')")
        request("/health/ready", status=503)
        request("/health/live")
        sql("DELETE FROM schema_migrations WHERE version=999")
        request("/health/ready")
    finally:
        app.terminate()
        app.wait(timeout=8)
    log.seek(0)
    logs = log.read()
    assert first_id.encode() in logs and b"duration_us=" in logs
    assert b"private-code-marker" not in logs and b"fixture-secret" not in logs
    assert b"private-title-marker" not in logs and b"private-query-marker" not in logs
