"""Run against the disposable database provisioned by database.sh."""
import concurrent.futures
import json
import os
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
env = dict(os.environ, APP_PORT=str(port), PGUSER="reject_runtime")
server = subprocess.Popen(["build/dev/reject_api"], env=env)
try:
    for _ in range(100):
        try:
            request("GET")
            break
        except urllib.error.URLError:
            time.sleep(0.05)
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
finally:
    server.terminate()
    server.wait(timeout=5)
