"""Exercise both classifier adapters with synthetic mail and a local model stub."""
import json
import os
import socket
import secrets
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen


class Model(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["content-length"])))
        assert body["model"] == self.server.expected_model
        assert set(json.loads(body["messages"][1]["content"])) == {"sender", "subject", "snippet"}
        content = json.dumps(self.server.answer)
        if self.path == "/ollama":
            assert body["format"] == "json"
            result = {"message": {"content": content}}
        else:
            assert body["response_format"] == {"type": "json_object"}
            result = {"choices": [{"message": {"content": content}}]}
        self.send_response(200)
        self.end_headers()
        self.wfile.write(json.dumps(result).encode())


def sql(statement):
    subprocess.run(["psql", "-Xq", "-v", "ON_ERROR_STOP=1"], input=statement, text=True, check=True)


def exercise(protocol, model):
    sql("""DELETE FROM gmail_connection;
        INSERT INTO gmail_connection(mailbox) VALUES ('classifier@example.invalid');
        INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
        SELECT 'classifier@example.invalid',i::text,'t',now(),'Example','Interview invitation',
        'Model Fixture hiring a Designer' FROM generate_series(1,3) i;""")
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    env = dict(os.environ, APP_PORT=str(port), PGUSER="reject_runtime", LLM_API_KEY="",
               LLM_ENDPOINT=f"http://127.0.0.1:{model.server_port}/{protocol}", LLM_MODEL="fixture",
               LLM_PROTOCOL=protocol, LLM_SETTINGS_KEY=secrets.token_hex(32),
               LLM_OLLAMA_ENDPOINT=f"http://127.0.0.1:{model.server_port}/ollama")
    server = subprocess.Popen([os.environ["TEST_API_BINARY"]], env=env)

    def api(route, body=None, expected=200):
        req = Request(f"http://127.0.0.1:{port}/api/v1/{route}",
                      data=None if body is None else json.dumps(body).encode(),
                      headers={"Content-Type": "application/json"})
        try:
            res = urlopen(req, timeout=5)
        except HTTPError as error:
            res = error
        with res:
            assert res.status == expected, (route, res.status)
            return json.load(res)

    try:
        for _ in range(100):
            try:
                api("gmail/reviews")
                break
            except URLError:
                time.sleep(.05)
        model.expected_model = "fixture"
        model.answer = dict(kind="unrelated", confident=True, company="", title="")
        if protocol == "chat" and os.getenv("FOLLOW_BROWSER_TESTS") == "1":
            subprocess.run(["node", "--test", "agent/tests/settings.test.ts"], check=True, timeout=35,
                           env=dict(os.environ, FOLLOW_SETTINGS_TEST_ORIGIN=f"http://127.0.0.1:{port}"))
        defaults = api("gmail/ai-settings")
        assert defaults["provider"] == "server" and not defaults["saved"]
        draft = dict(provider="server", model="fixture", apiKey="")
        assert api("gmail/ai-test", draft) == {}
        assert api("gmail/ai-settings") == defaults
        api("gmail/ai-save", dict(draft, endpoint="https://example.invalid"), 400)
        api("gmail/ai-save", dict(draft, provider="unknown"), 400)
        api("gmail/ai-save", dict(draft, provider="openai"), 400)
        token = secrets.token_hex(32)
        cloud = dict(draft, provider="openai", apiKey=token)
        saved = api("gmail/ai-save", cloud)
        assert saved["hasKey"] and saved == api("gmail/ai-settings")
        assert token not in json.dumps(saved) and "apiKey" not in saved
        encrypted = subprocess.check_output(["psql","-XAtqc","SELECT sealed_key FROM ai_settings"],text=True).strip()
        assert len(encrypted) > len(token) and token not in encrypted
        api("gmail/ai-save", dict(draft, provider="gemini"), 400)
        api("gmail/ai-save", dict(cloud, apiKey="", model="new-model"))
        # No implicit credential sharing when moving between cloud providers.
        groq = dict(draft, provider="groq", model="openai/gpt-oss-20b")
        api("gmail/ai-save", groq, 400)
        groq_key = secrets.token_hex(32)
        configured = api("gmail/ai-save", dict(groq, apiKey=groq_key))
        assert configured["provider"] == "groq" and configured["hasKey"]
        assert groq_key not in json.dumps(configured) and configured == api("gmail/ai-settings")
        api("gmail/ai-save", groq)
        api("gmail/ai-save", dict(draft, provider="openai"), 400)
        assert api("gmail/ai-reset", {}) == defaults
        model.expected_model = "local-fixture"
        local = dict(draft, provider="ollama", model=model.expected_model)
        api("gmail/ai-save", local)
        assert api("gmail/classify", {})["decision"] == "ignored"
        assert api("gmail/reviews")==[]
        assert api("gmail/classified?page=1")["items"]==[]
        sql("""DELETE FROM filtered_emails;
          UPDATE gmail_messages SET thread_id='t',sender='Example', subject='Interview invitation',
            snippet='Model Fixture hiring a Designer'""")
        api("gmail/ai-reset", {})
        model.expected_model = "fixture"
        fields = {"companyName": "Model Fixture", "jobTitle": "Designer"}
        app = api("applications", fields, 201)
        assert api("gmail/classified?page=1") == {"more": False, "items": []}
        api("gmail/classified?page=0", expected=400)
        api("gmail/classified?page=1&scope=bad", expected=400)
        api("gmail/email?id=1", expected=404)
        api("gmail/email?id=bad%2Fpath", expected=400)
        model.answer = {"kind": "interview"}
        api("gmail/classify", {}, 502)
        model.answer.update(company="Model Fixture", title="Designer", confident=True)
        assert api("gmail/classify", {})["applicationId"] == app["id"]
        api("applications", fields, 201)
        assert api("gmail/classify", {})["decision"] == "review"
        model.answer.update(kind="assessment", confident=False)
        assert api("gmail/classify", {})["decision"] == "review"
        assert api("gmail/classify", {}) == {"processed": False}
        items = api("gmail/classified?page=1")["items"]
        assert [row["kind"] for row in items] == ["interview", "interview", "assessment"]
        assert [row["decision"] for row in items] == ["matched", "review", "review"]
        assert items[0]["title"] == "Designer" and items[0]["receivedAt"].endswith("Z")
        detail = api("gmail/email?id=" + items[0]["id"])
        assert detail["subject"] == "Interview invitation" and "body" not in detail
        assert "mailbox" not in detail and "message_id" not in detail
        assert [row["status"] for row in items] == ["saved", None, None]
        assert all(not {"sender", "subject", "snippet"}.intersection(row) for row in items)
        assert api("gmail/classified?scope=jobs&page=1")["items"] == items
        rows = api("gmail/reviews")
        assert len(rows) == 2
        for row, chosen in zip(rows, [app["id"], ""]):
            decision = {"message": row["id"], "mailbox": row["mailbox"], "applicationId": chosen}
            api("gmail/review", decision)
            api("gmail/review", decision, 409)
        assert api("gmail/reviews") == []
        assert {r["decision"] for r in api("gmail/classified?page=1")["items"]} == {"matched", "ignored"}
        sql("""UPDATE gmail_messages SET seen_in_scan=false WHERE message_id='1';
            INSERT INTO gmail_messages(mailbox,message_id,thread_id,received_at,sender,subject,snippet)
            SELECT 'classifier@example.invalid',i::text,'t',now(),'Example','Example','Example'
            FROM generate_series(10,20) i;
            INSERT INTO email_classifications(mailbox,message_id,kind,company,title,model,decision)
            SELECT mailbox,message_id,'interview','','','fixture','ignored'
            FROM gmail_messages WHERE length(message_id)=2""")
        api("gmail/email?id=1", expected=404)
        first = api("gmail/classified?page=1")
        second = api("gmail/classified?page=2")
        assert first["more"] and not second["more"]
        assert len(first["items"]) == 10 and len(second["items"]) == 3
        ids = {row["id"] for row in first["items"] + second["items"]}
        assert len(ids) == 13 and "1" not in ids
        assert api("applications/" + app["id"]) == app
    finally:
        server.terminate()
        server.wait(timeout=5)
        sql("DELETE FROM applications WHERE company_id IN (SELECT id FROM companies WHERE name='Model Fixture');")


with HTTPServer(("127.0.0.1", 0), Model) as model:
    threading.Thread(target=model.serve_forever, daemon=True).start()
    for protocol in ["chat", "ollama"]:
        exercise(protocol, model)
    model.shutdown()
