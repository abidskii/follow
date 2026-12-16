"""Private agent protocol, transaction and recovery tests on the CTest cluster."""
import json
import os
import subprocess
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer

binary = os.environ["FOLLOW_AGENT_BIN"]
source = "https://fixture.invalid/openings"
url = source + "/1"
job = dict(companyName="Fixture", jobTitle="Analyst", jobUrl=url)
answers = dict(name="Fixture", email="test@example.invalid", coverLetter="Example")
page = dict(destination=url + "/apply", pageHash="a" * 64)


def sql(query):
    return subprocess.check_output(["psql", "-XAtq", "-v", "ON_ERROR_STOP=1", "-c", query], text=True).strip()


def invoke(command, *outputs, fail=False, env=None):
    messages = [command, *({"output": result} for result in outputs)]
    run = subprocess.run([binary], env=env, check=False, timeout=10, capture_output=True,
                         input="".join(json.dumps(m) + "\n" for m in messages), text=True)
    frames = [json.loads(line) for line in run.stdout.splitlines()]
    assert len(frames) == len(messages), (command["command"], len(frames))
    assert run.returncode == int(fail), frames[-1].get("error")
    if fail:
        assert "error" in frames[-1]
        return
    return frames[-1]["result"]


discover = dict(command="discover", source=source)
invoke(discover, [job, {**job, "jobUrl": source + "/2", "companyName": " "}], fail=True)
assert sql("SELECT count(*) FROM agent_journal") == "0"
[app_id] = invoke(discover, [job, job])
assert invoke(discover, [job]) == []
prepare = dict(command="prepare", id=app_id, answers=answers)
journal = dict(command="journal", id=app_id)
assert invoke(journal)[0]["state"] == "discovered"


class Model(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        request = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        context = json.loads(request["messages"][1]["content"])
        assert set(context) == {"companyName", "jobTitle", "description", "facts"}
        content = json.dumps(self.server.answer)
        self.send_response(200)
        self.end_headers()
        self.wfile.write(json.dumps(dict(choices=[dict(message=dict(content=content))])).encode())


with HTTPServer(("127.0.0.1", 0), Model) as model:
    threading.Thread(target=model.serve_forever, daemon=True).start()
    env = dict(os.environ, LLM_MODEL="fixture", LLM_PROTOCOL="chat",
               LLM_ENDPOINT=f"http://127.0.0.1:{model.server_port}/model")
    prompt = dict(command="draft", id=app_id, facts="Synthetic experience")
    model.answer = {"coverLetter": "Example"}
    assert invoke(prompt, env=env) == model.answer
    model.answer["command"] = "submit"
    invoke(prompt, fail=True, env=env)
    model.shutdown()

review = invoke(prepare, page)
ticket = review["ticket"]
submit = dict(prepare, command="submit", ticket=ticket)
invoke(dict(prepare, command="submit"), fail=True)
invoke(dict(submit, answers={**answers, "name": "Someone else"}), page, fail=True)
invoke(submit, dict(page, destination=url + "/different"), fail=True)
assert invoke(journal)[0]["state"] == "prepared"
assert "coverLetter" not in json.dumps(invoke(journal))
# A lost response must block even a separately prepared duplicate.
other = invoke(prepare, page)["ticket"]
invoke(submit, page, {"accepted": True, "ticket": other}, fail=True)
assert invoke(journal)[0]["state"] == "uncertain"
invoke(dict(submit, ticket=other), page, fail=True)
resolve = dict(command="resolve", id=app_id, decision="not_sent", ticket=ticket)
assert invoke(resolve)["state"] == "not_sent"
invoke(resolve, fail=True)
invoke(submit, page, fail=True)
# An interrupted child leaves its reservation committed before the request.
with subprocess.Popen([binary], text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as child:
    child.stdin.write(json.dumps(dict(submit, ticket=other)) + "\n")
    child.stdin.flush()
    assert json.loads(child.stdout.readline())["tool"] == "inspect"
    child.stdin.write(json.dumps({"output": page}) + "\n")
    child.stdin.flush()
    assert json.loads(child.stdout.readline())["tool"] == "submit"
    invoke(dict(resolve, ticket=other), fail=True)
    child.kill()
    child.wait()
assert invoke(journal)[0]["state"] == "uncertain"
assert invoke(dict(resolve, ticket=other, decision="submitted"))["tracker"] == "applied"
assert sql("SELECT status||':'||version FROM applications WHERE job_url='https://fixture.invalid/openings/1'") == "applied:2"
assert sql("""SELECT string_agg(h.to_status::text,',' ORDER BY h.id)
 FROM application_status_history h JOIN applications a ON h.application_id=a.id
 WHERE a.job_url='https://fixture.invalid/openings/1'""") == "saved,applied"

# Stale approvals cannot be reused after a dashboard edit.
[second] = invoke(discover, [{**job, "jobUrl": source + "/2"}])
second_prepare = dict(prepare, id=second)
stale = invoke(second_prepare, page)["ticket"]
sql("UPDATE applications SET version=version+1 WHERE job_url='https://fixture.invalid/openings/2'")
invoke(dict(submit, id=second, ticket=stale), page, fail=True)
fresh = invoke(second_prepare, page)["ticket"]
receipt = dict(accepted=True, ticket=fresh)
assert invoke(dict(submit, id=second, ticket=fresh), page, receipt)["tracker"] == "applied"
sql("DELETE FROM applications WHERE job_url='https://fixture.invalid/openings/2'")
assert invoke(discover, [{**job, "jobUrl": source + "/2"}]) == []
assert invoke(dict(journal, id=second))[0]["resolution"] == "receipt"
