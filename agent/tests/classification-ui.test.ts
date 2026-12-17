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
  let recovered = false;
  let job: Record<string, unknown> | undefined;
  await page.route('**/*', async route => {
    const request = route.request();
    const path = new URL(request.url()).pathname;
    if (!path.startsWith('/api/')) {
      return route.fulfill({ path: new URL(path === '/' ? 'index.html' : path.slice(1), dist).pathname });
    }
    switch (path.split('/').pop()) {
      case 'status':
        return route.fulfill({ json: { mailbox: 'fixture@example.invalid', connected: true, messages: 8, recent: [] } });
      case 'reviews':
        return route.fulfill({ json: [] });
      case 'filtered':
        return route.fulfill({ json: { more: false, items: recovered ? [] : [
          { mailbox: 'fixture@example.invalid', id: 'm', subject: 'Your receipt', reason: 'Shopping or delivery' },
        ] } });
      case 'queue-filtered':
        assert.deepEqual(request.postDataJSON(), { mailbox: 'fixture@example.invalid', message: 'm' });
        recovered = true;
        job = { id: '2', kind: 'classify', state: 'succeeded' };
        return route.fulfill({ status: 202, json: job });
      case 'jobs':
        return route.fulfill({ json: job ? [job] : [] });
      case 'queue-classify-all':
        job = { id: '1', kind: 'classify', state: 'queued', total: 8, processed: 2, related: 1, unrelated: 0, filtered: 1, skipped: 1 };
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
    recovered = false;
    await page.setViewportSize({ width, height: 720 });
    await page.goto('http://fixture.invalid/?width=' + width + '#gmail');
    await button('Classify all').click();
    await page.getByText('25%', { exact: true }).waitFor();
    assert(await button('Classify next email').isDisabled());
    assert.equal(await page.getByRole('progressbar').getAttribute('value'), '2');
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.getByText(/1 filtered locally/).waitFor();
    await button('Pause').click();
    await button('Resume').waitFor();
    await page.reload();
    await button('Resume').click();
    await button('Pause').waitFor();
    await button('Cancel').click();
    await page.getByText('Classification cancelled').waitFor();
    assert(await button('Classify all').isEnabled());
    await page.getByText('Skipped emails', { exact: true }).click();
    await page.getByText('Shopping or delivery').waitFor();
    await button('Send to AI').click();
    await page.getByText('No skipped emails.').waitFor();
  }
});
