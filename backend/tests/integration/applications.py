"""Run against the disposable database provisioned by database.sh."""
import concurrent.futures
import json
import os
import secrets
import urllib.parse
import socket
import subprocess
import time
import urllib.error
import urllib.request


def request(method, path="", body=None, expected=200, resource="applications"):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(f"{base}/{resource}{path}", data=data, method=method,
                                 headers={"Content-Type": "application/json"})
    try:
        response = urllib.request.urlopen(req, timeout=5)
    except urllib.error.HTTPError as error:
        response = error
    with response:
        raw = response.read()
        assert response.status == expected, (method, path, response.status, raw)
        return json.loads(raw) if raw else None


with socket.socket() as sock:
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
base = f"http://127.0.0.1:{port}/api/v1"
env = dict(os.environ, APP_PORT=str(port), PGUSER="reject_runtime",
           GMAIL_CLIENT_ID="synthetic", GMAIL_CLIENT_SECRET="synthetic",
           GMAIL_TOKEN_KEY=secrets.token_hex(32), GMAIL_REDIRECT_URI=base + "/gmail/callback")
server = subprocess.Popen([os.environ.get("TEST_API_BINARY", "build/dev/reject_api")], env=env)
try:
    for _ in range(100):
        try:
            request("GET")
            break
        except urllib.error.URLError:
            time.sleep(0.05)
    assert request("GET", resource="gmail/status") == {"connected": False, "mailbox": None, "messages": 0, "recent": []}
    request("POST", body={"unexpected": True}, resource="gmail/connect", expected=400)
    consent = request("POST", body={}, resource="gmail/connect")
    target = urllib.parse.urlsplit(consent["url"])
    options = urllib.parse.parse_qs(target.query)
    assert target.hostname == "accounts.google.com"
    assert options["scope"] == ["https://www.googleapis.com/auth/gmail.readonly"]
    assert options["code_challenge_method"] == ["S256"]
    assert options["redirect_uri"] == [env["GMAIL_REDIRECT_URI"]]
    request("GET", "?code=fixture&state=invalid", resource="gmail/callback", expected=400)
    empty = request("GET", resource="analytics")
    zeros = {"submitted": 0, "responded": 0, "interviewed": 0}
    assert empty["totals"] == zeros
    assert empty["responseRate"] is None and empty["interviewRate"] is None
    months = [row["month"] for row in empty["months"]]
    assert len(months) == len(set(months)) == 6 and months == sorted(months)
    assert empty["months"] == [{"month": month, **zeros} for month in months]
    request("GET", "?status=saved", resource="analytics", expected=400)
    empty_counts = dict.fromkeys(
        ["saved", "applied", "assessment", "interview", "rejected", "offer", "withdrawn"], 0)
    assert request("GET", resource="dashboard") == {"total": 0, "counts": empty_counts}
    request("POST", body={"jobTitle": "Developer"}, expected=400)
    row = request("POST", body={"companyName": " Acme ", "jobTitle": "A%_Role"}, expected=201)
    path = "/" + row["id"]
    assert row["companyName"] == "Acme" and row["status"] == "saved"
    assert request("GET", path) == row
    request("POST", body={"companyName": "Beta", "jobTitle": "Analyst", "status": "offer"}, expected=201)
    assert request("GET", resource="dashboard") == {"total": 2, "counts": {**empty_counts, "saved": 1, "offer": 1}}
    page = request("GET", "?status=offer&status=saved&sort=companyName&direction=asc&pageSize=1")
    assert page["total"] == 2 and page["items"] == [row]
    assert request("GET", "?page=3&pageSize=1") == {"items": [], "total": 2}
    assert request("GET", "?q=%25_&status=saved")["items"] == [row]
    request("GET", "?pageSize=101", expected=400)
    request("PATCH", path, {"version": 1, "jobUrl": "file:///tmp"}, 400)
    assert request("PATCH", path, {"version": 1}) == row

    def race(status):
        try:
            return request("PATCH", path, {"version": 1, "status": status})
        except AssertionError as error:
            assert error.args[0][2] == 409
            return None

    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        winners = [r for r in pool.map(race, ["assessment", "interview"]) if r]
    assert len(winners) == 1 and winners[0]["version"] == 2
    history = request("GET", path + "/history")
    assert [(h["fromStatus"], h["toStatus"]) for h in history] == [
        (None, "saved"), ("saved", winners[0]["status"])]
    request("DELETE", path + "?version=1", expected=409)
    request("DELETE", path + "?version=2", expected=204)
    assert request("GET", resource="dashboard") == {"total": 1, "counts": {**empty_counts, "offer": 1}}
    first = request("POST", body={"companyName": "Tie", "jobTitle": "Same"}, expected=201)
    second = request("POST", body={"companyName": "Tie", "jobTitle": "Same"}, expected=201)
    for direction, expected in [("asc", [first, second]), ("desc", [second, first])]:
        for number, item in enumerate(expected, start=1):
            page = request("GET", f"?q=Tie&sort=jobTitle&direction={direction}&pageSize=1&page={number}")
            assert page == {"total": 2, "items": [item]}
    request("GET", path, expected=404)
    request("GET", path + "/history", expected=404)
    # One direct offer and two saved records already exist. Withdrawal alone
    # supplies no evidence of submission. Re-entering a stage counts only once.
    request("POST", body={"companyName": "Fixture", "jobTitle": "Closed", "status": "withdrawn"}, expected=201)
    request("POST", body={"companyName": "Fixture", "jobTitle": "Open", "status": "applied"}, expected=201)
    edited = first
    for status in ["applied", "assessment", "interview", "applied", "interview", "withdrawn"]:
        edited = request("PATCH", "/" + first["id"], {"version": edited["version"], "status": status})
    # Place submission outside the chart and first response in the preceding
    # UTC month. Lifetime statistics still include both events.
    subprocess.run(["psql", "-X", "-v", "ON_ERROR_STOP=1", "-v", "app_id=" + first["id"]],
                   input="""UPDATE application_status_history
                            SET changed_at = (date_trunc('month', now() AT TIME ZONE 'UTC')
                              - CASE WHEN to_status = 'assessment' THEN interval '1 month'
                                     ELSE interval '7 months' END) AT TIME ZONE 'UTC'
                            WHERE application_id = :'app_id'
                              AND (to_status = 'assessment' OR from_status = 'saved');""",
                   text=True, check=True, stdout=subprocess.DEVNULL)
    stats = request("GET", resource="analytics")
    assert stats["totals"] == {"submitted": 3, "responded": 2, "interviewed": 1}
    assert stats["responseRate"] == 2/3 and stats["interviewRate"] == 1/3
    assert stats["months"][-2] == {"month": months[-2], **zeros, "responded": 1}
    assert stats["months"][-1] == {"month": months[-1], "submitted": 2, "responded": 1, "interviewed": 1}
    request("DELETE", "/" + edited["id"] + "?version=" + str(edited["version"]), expected=204)
    stats = request("GET", resource="analytics")
    assert stats["totals"] == {"submitted": 2, "responded": 1, "interviewed": 0}
    assert stats["months"][-2] == {"month": months[-2], **zeros}
finally:
    server.terminate()
    server.wait(timeout=5)
