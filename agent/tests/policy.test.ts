import assert from 'node:assert/strict';
import test from 'node:test';
import { worker } from '../src/worker.ts';
import { site, answers } from './site.ts';

test('default deny, off-site targets and unapproved writes never reach a site', async (t) => {
  const { policy, state, close } = await site();
  t.after(close);
  await assert.rejects(worker({ command: 'discover' }, {})('discover', policy.FOLLOW_SOURCE));
  const run = worker({ command: 'prepare', answers }, policy);
  await assert.rejects(run('inspect', 'https://other.invalid/jobs/1'));
  await assert.rejects(run('inspect', policy.FOLLOW_JOB_PREFIX + '../other'));
  await assert.rejects(run('submit', {}));
  assert.deepEqual(state.reads, []);
  assert.deepEqual(state.posts, []);
});

test('honor robots, redirects, challenges, extra controls and destination restrictions', async (t) => {
  const { policy, state, close } = await site();
  t.after(close);
  const run = worker({ command: 'prepare', answers }, policy);
  const job = policy.FOLLOW_JOB_PREFIX + '1';
  state.robots = 'User-agent: FollowAgent\nDisallow: /jobs/';
  await assert.rejects(run('inspect', job));
  assert.deepEqual(state.reads, ['/robots.txt']);
  state.robots = 'User-agent: *\nAllow: /';
  await assert.rejects(run('inspect', policy.FOLLOW_JOB_PREFIX + 'redirect'));
  const form = state.html;
  for (const html of [
    form + '<div class="captcha"></div>',
    form.replace('/apply/1', 'https://other.invalid/apply'),
    form.replace('</form>', '<input type="hidden" name="extra"></form>'),
  ]) {
    state.html = html;
    await assert.rejects(run('inspect', job));
  }
  state.html = form + '<img src="https://other.invalid/"><script>document.forms[0].submit()</script>';
  await assert.rejects(run('inspect', job));
  state.html = form;
  state.robots = 'User-agent: *\nDisallow: /apply/';
  await assert.rejects(run('inspect', job));
  state.robots = 'User-agent: *\nAllow: /';
  assert.equal(
    ((await run('inspect', job)) as { destination: string }).destination,
    policy.FOLLOW_SUBMIT_URL,
  );
  assert(!state.reads.includes('/unexpected'));
  assert.equal(state.posts.length, 0);
});
