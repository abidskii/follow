import assert from 'node:assert/strict';
import { existsSync } from 'node:fs';
import test from 'node:test';
import { chromium } from 'playwright';

const dist = new URL('../../frontend/dist/', import.meta.url);
test('Gmail batch controls and progress survive navigation at desktop and phone widths', {
  skip: !existsSync(new URL('index.html', dist)),
}, async t => {
  const browser = await chromium.launch();
  t.after(() => browser.close());
  const page = await browser.newPage();
  page.setDefaultTimeout(6000);
  let job: Record<string, unknown> | undefined;
  await page.route('**/*', async route => {
    const request = route.request();
    const path = new URL(request.url()).pathname;
    if (!path.startsWith('/api/')) {
      return route.fulfill({ path: new URL(path === '/' ? 'index.html' : path.slice(1), dist).pathname });
    }
    switch (path.split('/').pop()) {
      case 'status':
        return route.fulfill({ json: { mailbox: 'fixture@example.invalid', connected: true, messages: 8 } });
      case 'email': {
        const id = new URL(request.url()).searchParams.get('id');
        const data = { subject: 'Interview invitation', sender: 'Hiring team', snippet: 'Saved excerpt',
          receivedAt: '2026-01-01T12:00:00Z', company: 'Example', title: 'Designer' };
        if (id === '1') return route.fulfill({ json: data });
        if (id !== '2') return route.fulfill({ status: 404, json: { error: { message: 'Classified email not found' } } });
        const html = '<style>hidden</style><p>Full message &amp; schedule</p><script>bad()</script><img src="https://remote.invalid/track">';
        return route.fulfill({ json: { ...data, mimeType: 'text/html', body: Buffer.from(html).toString('base64url') } });
      }
      case 'classified': {
        const params = new URL(request.url()).searchParams;
        const second = params.get('page') === '2';
        const mail = { id: '1', subject: 'Interview invitation', sender: 'Fixture', company: 'Example',
          title: 'Designer', kind: 'interview', decision: 'matched', status: 'applied', receivedAt: '2026-01-01T12:00:00Z' };
        const assessment = { ...mail, id: '2', subject: 'Technical assessment', kind: 'assessment', decision: 'review', status: null };
        return route.fulfill({ json: { more: !!job && !second,
          items: !job ? [] : second ? [assessment] : [mail] } });
      }
      case 'reviews':
        return route.fulfill({ json: [] });
      case 'jobs': {
        const mode = new URL(request.url()).searchParams.get('activity');
        if (!mode || !job || job.state !== 'running') return route.fulfill({ json: job ? [job] : [] });
        const common = { provider: 'groq', model: 'fixture', attempt: 1, elapsedMs: 1200 };
        const activity = [
          { ...common, generation: '3', position: 3, stage: 'Waiting for model',
            ...(mode === 'reveal' ? { sender: 'Synthetic sender', subject: 'Pending example' } : {}) },
          { ...common, generation: '2', position: 2, stage: 'Matching application', outcome: 'Needs review',
            subject: 'Interview invitation', messageId: '1', apiMs: 850, httpStatus: 200,
            response: { kind: 'interview', confident: true, company: 'Example', title: 'Designer' } },
        ];
        return route.fulfill({ json: [{ ...job, activity }] });
      }
      case 'queue-classify-all':
        job = { id: '1', kind: 'classify', state: 'running', total: 8, processed: 2, related: 1, unrelated: 0, filtered: 1, skipped: 1 };
        return route.fulfill({ status: 202, json: job });
      case 'classification-control': {
        const { action, id } = request.postDataJSON();
        assert.equal(id, job?.id);
        job = { ...job, paused: Number(action === 'pause'), state: action === 'cancel' ? 'cancelled' : 'queued' };
        return route.fulfill({ json: job });
      }
      default:
        return route.abort();
    }
  });
  const button = (name: string) => page.getByRole('button', { name, exact: true });
  for (const width of [1280, 320]) {
    job = undefined;
    await page.setViewportSize({ width, height: 720 });
    await page.goto('http://fixture.invalid/?width=' + width + '#gmail');
    await page.getByText(/No job-related emails classified yet/).waitFor();
    assert.equal(await page.getByText('Recent imports').count(), 0);
    const openClassification = page.getByRole('link', { name: 'Email classification', exact: true });
    const tools = page.getByRole('region', { name: 'Gmail actions' });
    const mailbox = await page.getByRole('region', { name: 'Mailbox' }).boundingBox();
    const actions = await tools.boundingBox();
    assert(mailbox && actions && actions.y >= mailbox.y + mailbox.height);
    assert(await tools.getByRole('button', { name: 'AI settings', exact: true }).isVisible());
    const syncBox = await button('Sync Gmail').boundingBox();
    const classifyBox = await openClassification.boundingBox();
    assert(syncBox && classifyBox && syncBox.height >= 68 && classifyBox.height >= 68);
    assert(width === 320 ? classifyBox.y > syncBox.y : classifyBox.y === syncBox.y);
    assert.equal(await button('Classify all').count(), 0);
    await openClassification.click();
    await page.getByRole('heading', { name: 'Email classification' }).waitFor();
    assert.equal(await page.getByRole('heading', { name: 'Needs review' }).count(), 0);
    await button('Classify all').click();
    await button('Pause').waitFor();
    const activity = page.getByRole('region', { name: 'Classification activity' });
    await activity.getByText(/Email 3 · Waiting for model/).waitFor();
    assert.equal(await activity.getByText('Pending example').count(), 0);
    await activity.getByRole('checkbox').check();
    await activity.getByText('Pending example').waitFor();
    await activity.locator('summary').click();
    await activity.getByText(/HTTP 200/).waitFor();
    assert.equal(JSON.parse(await activity.locator('pre').innerText()).kind, 'interview');
    assert.equal(await activity.getByRole('link', { name: 'Read email' }).getAttribute('href'), '#gmail/1/1');
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.getByRole('link', { name: 'Back to Gmail' }).click();
    const table = page.getByRole('table', { name: 'Classified emails' });
    await table.getByText('Designer').waitFor();
    assert.equal(await table.getByRole('row').count(), 2);
    assert.equal(await table.getByRole('columnheader').count(), width === 320 ? 2 : 5);
    assert.match(await table.innerText(), /Example/);
    assert.match(await table.innerText(), /Applied/);
    assert.doesNotMatch(await table.innerText(), /Interview invitation|Fixture/);
    await button('Next').click();
    await table.getByText('Assessment', { exact: true }).waitFor();
    assert.match(await table.innerText(), /Needs review/);
    await table.getByText('Assessment', { exact: true }).click();
    await page.getByRole('heading', { name: 'Interview invitation' }).waitFor();
    assert.equal(await page.locator('.email-body').innerText(), 'Full message & schedule');
    assert.equal(await page.locator('article img, article script').count(), 0);
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.reload();
    await page.getByText('Full message & schedule').waitFor();
    await page.getByRole('link', { name: 'Back to classified emails' }).click();
    await table.getByText('Assessment', { exact: true }).waitFor();
    await button('Previous').click();
    await table.getByText('Interview', { exact: true }).waitFor();
    assert.doesNotMatch(await table.innerText(), /Assessment/);
    await table.getByRole('link', { name: 'Designer' }).press('Enter');
    await page.getByText('Saved excerpt').waitFor();
    await page.getByText(/Full message unavailable/).waitFor();
    await page.goBack();
    await openClassification.click();
    await page.getByText('25%', { exact: true }).waitFor();
    assert(!await activity.getByRole('checkbox').isChecked());
    assert(await button('Classify next email').isDisabled());
    assert.equal(await page.getByRole('progressbar').getAttribute('value'), '2');
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.getByText(/1 filtered locally/).waitFor();
    await button('Pause').click();
    await button('Resume').waitFor();
    await page.reload();
    await button('Resume').click();
    await button('Pause').waitFor();
    job = { ...(job as Record<string, unknown> | undefined), paused: 1, retryAfter: 45, detail: 'Groq rate limit reached' };
    await page.getByText(/Groq rate limit reached/).waitFor();
    assert(await button('Resume').isDisabled());
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.getByRole('link', { name: 'Analytics' }).click();
    await page.getByRole('link', { name: 'Open classification' }).click();
    await button('Resume').waitFor();
    assert(await button('Resume').isDisabled());
    job.retryAfter = 0;
    await page.getByText(/Resume when your quota/).waitFor();
    assert(await button('Resume').isEnabled());
    await button('Cancel').click();
    await page.getByText('Classification cancelled').waitFor();
    assert(await button('Classify all').isEnabled());
    assert.equal(await page.getByText('Skipped emails').count(), 0);
  }
});

test('Sync Gmail stays visible and is enabled only for a connected, idle mailbox with known job status', {
  skip: !existsSync(new URL('index.html', dist)),
}, async t => {
  const browser = await chromium.launch();
  t.after(() => browser.close());
  const page = await browser.newPage();
  page.setDefaultTimeout(6000);
  let connected = true;
  let state = '';
  let available = false;
  const sync = page.getByRole('button', { name: 'Sync Gmail' });
  const panel = page.getByRole('region', { name: 'Gmail sync' });
  await page.route('**/*', async route => {
    const path = new URL(route.request().url()).pathname;
    if (!path.startsWith('/api/')) {
      return route.fulfill({ path: new URL(path === '/' ? 'index.html' : path.slice(1), dist).pathname });
    }
    const job = { id: '1', kind: 'sync', state, elapsedSeconds: 12, processed: 5, imported: 2,
      detail: state === 'queued' || state === 'failed' ? 'Mailbox unavailable' : '' };
    switch (path.split('/').pop()) {
      case 'status':
        return route.fulfill({ json: { mailbox: 'fixture@example.invalid', connected, messages: 0 } });
      case 'jobs':
        if (!available) return route.fulfill({ status: 503, json: {} });
        return route.fulfill({ json: state ? [job] : [] });
      case 'queue-sync':
        state = 'queued';
        return route.fulfill({ status: 202, json: { ...job, state } });
      case 'classified':
        return route.fulfill({ json: { items: [], more: false } });
      default:
        return route.fulfill({ json: [] });
    }
  });
  await page.goto('http://fixture.invalid/#gmail');
  await page.getByText(/Unable to refresh job status/).waitFor();
  assert(await sync.isVisible() && await sync.isDisabled());
  available = true;
  await sync.waitFor();
  assert.equal(await panel.count(), 0);
  await sync.click();
  await panel.getByText('Retrying Gmail sync…').waitFor();
  await page.getByRole('progressbar', { name: 'Syncing Gmail' }).waitFor();
  assert(await sync.isVisible() && await sync.isDisabled());
  state = 'running';
  await page.reload();
  await page.getByRole('progressbar', { name: 'Syncing Gmail' }).waitFor();
  assert(await sync.isVisible() && await sync.isDisabled());
  await panel.getByText(/5 emails processed/).waitFor();
  state = 'succeeded';
  await panel.waitFor({ state: 'detached' });
  assert(await sync.isEnabled());
  assert.equal(await panel.count(), 0);
  assert.equal(await page.getByLabel('Elapsed time').count(), 0);
  state = 'failed';
  await page.getByRole('alert').filter({ hasText: 'Sync failed. Mailbox unavailable' }).waitFor();
  assert.equal(await panel.count(), 0);
  assert(await sync.isEnabled());
  await page.getByRole('button', { name: 'Disconnect', exact: true }).click();
  assert(await sync.isVisible() && await sync.isDisabled());
  connected = false;
  await page.reload();
  await page.getByText('Reconnect required').waitFor();
  assert(await sync.isVisible() && await sync.isDisabled());
});
