"""Private deployment boundaries, transaction rollback, and diagnostics."""
import json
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
           APP_PUBLIC_ORIGIN="https://tracker.example.invalid")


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


with tempfile.TemporaryFile() as log:
    app = subprocess.Popen([env["TEST_API_BINARY"]], env=env, stdout=log, stderr=log)
    try:
        for _ in range(100):
            try:
                request("/health/ready")
                break
            except URLError:
                time.sleep(.05)
        request("/api/v1/dashboard", headers={"Host": "untrusted.invalid"}, status=403)
        request("/api/v1/applications", {}, headers={"Origin": "https://untrusted.invalid"}, status=403)
        headers, _ = request("/api/v1/applications?q=private-query-marker")
        assert headers["Cache-Control"] == "no-store"
        assert headers["X-Content-Type-Options"] == "nosniff"
        first_id = headers["X-Request-ID"]
        fields = {"companyName": "Release fixture", "jobTitle": "private-title-marker"}
        headers, body = request("/api/v1/applications", fields, headers={
            "Host": "tracker.example.invalid", "Origin": env["APP_PUBLIC_ORIGIN"]}, status=201)
        assert headers["X-Request-ID"] and headers["X-Request-ID"] != first_id
        row = json.loads(body)
        path = "/api/v1/applications/" + row["id"]
        _, before = request(path + "/history")
        sql("ALTER TABLE application_status_history ADD CONSTRAINT release_fixture_failure CHECK (to_status <> 'interview') NOT VALID")
        _, error = request(path, {"version": row["version"], "status": "interview"}, method="PATCH", status=500)
        assert b"release_fixture_failure" not in error
        assert json.loads(request(path)[1]) == row
        assert request(path + "/history")[1] == before
        sql("ALTER TABLE application_status_history DROP CONSTRAINT release_fixture_failure")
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
    assert b"private-title-marker" not in logs and b"private-query-marker" not in logs
