import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import test from 'node:test';
import { site, answers } from './site.ts';

test(
  'operator commands reach the real tracker and a local synthetic form once',
  {
    skip: process.env.FOLLOW_BROWSER_TESTS !== '1' || !process.env.FOLLOW_AGENT_BIN,
  },
  async (t) => {
    const { policy, state, close } = await site();
    t.after(close);
    async function run(args: string[], success = true, values = answers) {
      const child = spawn(process.execPath, ['agent/src/cli.ts', ...args], {
        env: { ...process.env, ...policy },
      });
      const exit = once(child, 'close');
      let stdout = '',
        stderr = '';
      child.stdout.on('data', (chunk) => (stdout += chunk));
      child.stderr.on('data', (chunk) => (stderr += chunk));
      child.stdin.end(JSON.stringify(values));
      assert.equal((await exit)[0], success ? 0 : 1, stderr);
      if (success) return JSON.parse(stdout);
    }
    const [id] = await run(['discover']);
    assert.deepEqual(await run(['discover']), []);
    const draft = await run(['prepare', id]);
    assert.deepEqual(draft.answers, answers);
    assert.equal(draft.destination, policy.FOLLOW_SUBMIT_URL);
    await run(['submit', id], false);
    const submit = ['submit', id, '--approve', draft.ticket];
    await run(submit, false, { ...answers, name: 'Changed' });
    policy.FOLLOW_SUBMIT_ALLOWED = 'no';
    await run(submit, false);
    policy.FOLLOW_SUBMIT_ALLOWED = 'yes';
    policy.FOLLOW_SUBMIT_URL += '/different';
    await run(submit, false);
    policy.FOLLOW_SUBMIT_URL = draft.destination;
    const original = state.html;
    state.html += '<p>Updated terms</p>';
    await run(submit, false);
    state.html = original;
    assert.equal(state.posts.length, 0);
    assert.equal((await run(submit)).tracker, 'applied');
    await run(submit, false);
    assert.equal(state.posts.length, 1);
    assert.deepEqual(Object.fromEntries(new URLSearchParams(state.posts[0].body)), answers);
    assert.equal(state.posts[0].ticket, draft.ticket);
    assert.equal((await run(['journal', id]))[0].resolution, 'receipt');
  },
);
