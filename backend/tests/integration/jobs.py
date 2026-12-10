"""Queue recovery and concurrency against the disposable cluster and a delayed local model."""
import concurrent.futures
import json
import os
import socket
import subprocess
import threading
import time
import urllib.request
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
        data = dict(kind="unrelated", confident=True, company="", title="")
        content = json.dumps({"choices": [{"message": {"content": json.dumps(data)}}]})
        try:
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

    def api(path, post=False):
        req = urllib.request.Request(f"http://127.0.0.1:{port}/api/v1/gmail/{path}",
                                     data=b"{}" if post else None, headers={"Content-Type": "application/json"})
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
        server.kill()
        server.wait()
        model.release.set()
        server = start()
        wait(lambda: state() == "succeeded")
        assert sql("SELECT count(*) FROM email_classifications") == "1"
        assert api("jobs")[0]["attempts"] == 2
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
        assert sql("SELECT count(*) FROM email_classifications") == "4"
    finally:
        model.release.set()
        server.terminate()
        server.wait(timeout=6)
        model.shutdown()
