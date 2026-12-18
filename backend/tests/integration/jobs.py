"""Queue recovery and concurrency against the disposable cluster and a delayed local model."""
import concurrent.futures
import json
import os
import socket
import subprocess
import threading
import time
import urllib.request
import urllib.error
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


class Provider(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        self.rfile.read(int(self.headers["Content-Length"]))
        with self.server.lock:
            self.server.starts.append(time.monotonic())
        self.server.entered.set()
        self.server.release.wait(15)
        data = dict(kind=self.server.category, confident=True, company="Fixture Inc", title="Designer")
        content = json.dumps({"choices": [{"message": {"content": json.dumps(data)}}]})
        try:
            if self.server.limited:
                self.send_response(429)
                if self.server.limited > 0:
                    self.send_header("Retry-After", str(self.server.limited))
                self.end_headers()
                return
            self.send_response(200)
            self.end_headers()
            self.wfile.write(content.encode())
        except (BrokenPipeError, ConnectionResetError):
            pass


def sql(statement):
    return subprocess.check_output(["psql", "-XAtq", "-v", "ON_ERROR_STOP=1", "-c", statement], text=True).strip()


def wait(check, seconds=16):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if check():
            return
        time.sleep(.08)
    raise AssertionError("Job did not reach expected state")


with ThreadingHTTPServer(("127.0.0.1", 0), Provider) as model:
    model.lock = threading.Lock()
    model.starts = []
    model.limited = 0
    model.category = "unrelated"
    model.entered = threading.Event()
    model.release = threading.Event()
    threading.Thread(target=model.serve_forever, daemon=True).start()
    sql("""DELETE FROM gmail_connection;
        INSERT INTO gmail_connection(mailbox) VALUES ('jobs@example.invalid');
        INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
        SELECT 'jobs@example.invalid',i::text,'t',now(),'Fixture','Fixture','Fixture' FROM generate_series(1,6) i""")
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    env = dict(os.environ, APP_PORT=str(port), PGUSER="reject_runtime", LLM_MODEL="fixture",
               LLM_ENDPOINT=f"http://127.0.0.1:{model.server_port}/chat", LLM_API_KEY="",
               LLM_PROTOCOL="chat", JOB_WORKERS="4", JOB_TIMEOUT_SECONDS="2")

    def api(path, post=False, body=None):
        req = urllib.request.Request(f"http://127.0.0.1:{port}/api/v1/gmail/{path}",
                                     data=json.dumps(body or {}).encode() if post else None, headers={"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=4) as res:
            return json.load(res)

    def start():
        process = subprocess.Popen([os.environ["TEST_API_BINARY"]], env=env)
        for _ in range(100):
            try:
                api("jobs")
                return process
            except OSError:
                time.sleep(.05)
        process.kill()
        process.wait()
        raise AssertionError("API unavailable")

    def activity(mode="private"):
        return api("jobs?activity="+mode)[0]["activity"]

    def state():
        return api("jobs")[0]["state"]

    def submit():
        return api("queue-classify", True)["id"]

    server = start()
    try:
        with concurrent.futures.ThreadPoolExecutor(8) as pool:
            ids = list(pool.map(lambda _: submit(), range(12)))
        assert len(set(ids)) == 1
        assert model.entered.wait(4)
        assert "activity" not in api("jobs")[0]
        live = activity()[0]
        assert live["position"] == 1 and live["stage"] == "Waiting for model"
        assert not {"subject","sender","snippet"}.intersection(live)
        revealed = activity("reveal")[0]
        assert revealed["sender"] == revealed["subject"] == "Fixture"
        assert "snippet" not in revealed
        server.kill()
        server.wait()
        model.release.set()
        server = start()
        wait(lambda: state() == "succeeded")
        assert sql("SELECT count(*) FROM filtered_emails") == "1"
        assert api("jobs")[0]["attempts"] == 2
        result = activity("reveal")[0]
        assert result["httpStatus"] == 200 and result["apiMs"] >= 0
        assert result["response"] == dict(kind="unrelated", confident=True)
        assert not {"subject","sender","messageId","snippet"}.intersection(result)
        model.release.clear()
        submit()
        wait(lambda: state() == "failed", 24)
        assert api("jobs")[0]["attempts"] == 3
        model.entered.clear()
        submit()
        assert model.entered.wait(4)
        server.terminate()
        server.wait(timeout=5)
        assert sql("SELECT state FROM background_jobs ORDER BY id DESC LIMIT 1") == "queued"
        model.release.set()
        server = start()
        wait(lambda: state() == "succeeded")
        for _ in range(2):
            submit()
            wait(lambda: state() == "succeeded")
        assert model.starts[-1] - model.starts[-2] >= .90
        assert sql("SELECT count(*) FROM filtered_emails") == "4"
        # Snapshot the three pending imports. The next sync may add or remove messages.
        sql("""INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
            VALUES ('jobs@example.invalid','7','t',now(),'Fixture','Fixture','Fixture')""")
        model.release.clear()
        model.entered.clear()
        batch = api("queue-classify-all", True)
        assert batch["total"] == 3
        assert model.entered.wait(4)
        assert api("queue-classify-all", True)["id"] == batch["id"]

        def control(action):
            return api("classification-control", True, dict(id=batch["id"], action=action))

        try:
            submit()
            raise AssertionError("Single classification accepted during batch")
        except urllib.error.HTTPError as error:
            assert error.code == 409
        control("pause")
        try:
            api("ai-save", True, dict(provider="ollama", model="other", apiKey=""))
            raise AssertionError("Changed provider during classification")
        except urllib.error.HTTPError as error:
            assert error.code == 409
        model.release.set()
        wait(lambda: api("jobs")[0]["processed"] == 1)
        sql("""DELETE FROM gmail_messages WHERE message_id='6';
            INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
            VALUES ('jobs@example.invalid','8','t',now(),'Fixture','Fixture','Fixture')""")
        server.terminate()
        server.wait(timeout=5)
        server = start()
        assert api("jobs")[0]["paused"] == 1
        control("resume")
        wait(lambda: state() == "succeeded")
        row = api("jobs")[0]
        assert row["processed"] == row["total"] == 3
        assert row["skipped"] == 1 and row["unrelated"] == 2
        assert sql("SELECT count(*) FROM filtered_emails WHERE message_id='8'") == "0"
        model.release.clear()
        model.entered.clear()
        batch = api("queue-classify-all", True)
        assert batch["total"] == 1
        assert model.entered.wait(4)
        control("cancel")
        model.release.set()
        assert state() == "cancelled"
        assert api("queue-classify-all", True)["total"] == 1
        wait(lambda: state() == "succeeded")
        assert sql("SELECT count(*) FROM classification_batch_items") == "0"
        try:
            api("queue-classify-all", True)
            raise AssertionError("Empty classification batch accepted")
        except urllib.error.HTTPError as error:
            assert error.code == 409
        # Filtering must happen before the HTTP call, including single classification.
        calls = len(model.starts)
        assert api("ai-settings")["filterMode"] == "balanced"
        sql("""INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
          SELECT 'jobs@example.invalid',i::text,'t',now(),
          CASE WHEN i=13 THEN 'jobs@greenhouse.io' ELSE 'Fixture' END,
          CASE WHEN i=12 THEN 'Votre colis' ELSE 'Password reset' END,
          CASE WHEN i=14 THEN 'Votre candidature' ELSE 'Fixture' END
          FROM generate_series(10,14) i""")
        assert api("classify", True)["kind"] == "filtered"
        submit()
        wait(lambda: state() == "succeeded")
        assert len(model.starts) == calls
        assert api("queue-classify-all", True)["total"] == 3
        wait(lambda: state() == "succeeded")
        assert api("jobs")[0]["filtered"] == 1 and len(model.starts) == calls+2
        events = activity()
        assert [e["position"] for e in events] == [3,2,1]
        assert events[-1]["outcome"] == "Filtered locally" and "httpStatus" not in events[-1]
        assert sql("SELECT count(*) FROM filtered_emails WHERE message_id IN ('13','14')") == "2"
        assert api("classified?page=1")["items"] == []
        assert api("reviews") == []
        assert sql("SELECT count(*) FROM email_classifications") == "0"
        assert sql("SELECT count(*) FROM gmail_messages WHERE sender<>'' OR subject<>'' OR snippet<>'' OR thread_id<>''") == "0"
        assert not api("classify", True)["processed"]
        settings = dict(provider="server", model="fixture", apiKey="", filterMode="strict")
        assert api("ai-save", True, settings)["filterMode"] == "strict"
        sql("""INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
            VALUES ('jobs@example.invalid','15','t',now(),'Fixture','Hello','Checking in'),
                   ('jobs@example.invalid','16','t',now(),'Fixture','Your receipt','Example')""")
        assert api("classify", True)["decision"] == "No hiring signals"
        assert len(model.starts) == calls+2
        api("ai-save", True, dict(settings,filterMode="off"))
        assert api("classify", True)["kind"] == "unrelated"
        assert len(model.starts) == calls+3
        api("ai-reset", True)
        sql("""INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
            VALUES ('jobs@example.invalid','17','t',now(),'Fixture','Hello','Fixture')""")
        model.limited = 120
        before = len(model.starts)
        batch = api("queue-classify-all", True)
        wait(lambda: api("jobs")[0]["paused"] == 1)
        row = api("jobs")[0]
        assert row["processed"] == 0 and row["attempts"] == 0
        limited = activity()[0]
        assert limited["httpStatus"] == 429 and "rate limit" in limited["outcome"]
        assert "subject" not in limited and "response" not in limited
        assert 110 <= row["retryAfter"] <= 120 and row["detail"] == "AI provider rate limit reached"
        try:
            control("resume")
            raise AssertionError("Accepted early resume")
        except urllib.error.HTTPError as error:
            assert error.code == 409
        server.terminate()
        server.wait(timeout=5)
        server = start()
        assert api("jobs")[0]["paused"] and len(model.starts) == before + 1
        assert sql("SELECT count(*) FROM classification_batch_items") == "1"
        sql("UPDATE background_jobs SET available_at=now() WHERE paused")
        assert api("jobs")[0]["retryAfter"] == 0
        model.limited = 0
        model.category = "interview"
        control("resume")
        wait(lambda: state() == "succeeded")
        assert api("jobs")[0]["processed"] == 1 and len(model.starts) == before + 2
        result = activity()[0]
        assert result["outcome"] == "Needs review" and result["messageId"] == "17"
        assert result["response"] == dict(kind="interview",confident=True,company="Fixture Inc",title="Designer")
        sql("""INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
            VALUES ('jobs@example.invalid','18','t',now(),'Fixture','Hello','Fixture')""")
        model.limited = -1
        batch = dict(id=submit())
        wait(lambda: api("jobs")[0]["paused"] == 1)
        assert 55 <= api("jobs")[0]["retryAfter"] <= 60
        control("cancel")
        assert state() == "cancelled"
        server.terminate()
        server.wait(timeout=5)
        env["LLM_MODEL"] = ""
        server = start()
        try:
            api("queue-classify-all", True)
            raise AssertionError("Missing model accepted")
        except urllib.error.HTTPError as error:
            assert error.code == 503 and "AI settings" in json.load(error)["error"]["message"]
    finally:
        model.release.set()
        server.terminate()
        server.wait(timeout=6)
        model.shutdown()
